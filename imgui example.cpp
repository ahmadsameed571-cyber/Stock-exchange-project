#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <tchar.h>
#include <cstdlib>
#include <cmath>
#include <iostream>
#include <vector>
#include <queue>
#include <string>
#include <sstream>
#include <iomanip>
#include <algorithm>

#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"

// -----------------------------------------------------------------------------
// 1. DATA STRUCTURES: PRICE-TIME PRIORITY (AVL + FIFO QUEUE)
// -----------------------------------------------------------------------------
struct Order {
    int id;
    int volume;
};

struct PriceNode {
    double price;
    int totalVolume;
    std::queue<Order> orders;
    PriceNode* left;
    PriceNode* right;
    int height;

    PriceNode(double p, Order o) : price(p), totalVolume(o.volume), left(nullptr), right(nullptr), height(1) {
        orders.push(o);
    }
};

class OrderBookTree {
private:
    PriceNode* root;
    bool isBuyTree;

    int getHeight(PriceNode* N) { return N ? N->height : 0; }
    int getBalance(PriceNode* N) { return N ? getHeight(N->left) - getHeight(N->right) : 0; }

    PriceNode* rotateRight(PriceNode* y) {
        PriceNode* x = y->left;
        PriceNode* T2 = x->right;
        x->right = y;
        y->left = T2;
        y->height = 1 + std::max(getHeight(y->left), getHeight(y->right));
        x->height = 1 + std::max(getHeight(x->left), getHeight(x->right));
        return x;
    }

    PriceNode* rotateLeft(PriceNode* x) {
        PriceNode* y = x->right;
        PriceNode* T2 = y->left;
        y->left = x;
        x->right = T2;
        x->height = 1 + std::max(getHeight(x->left), getHeight(x->right));
        y->height = 1 + std::max(getHeight(y->left), getHeight(y->right));
        return y;
    }

    PriceNode* insert(PriceNode* node, double price, Order order) {
        if (!node) return new PriceNode(price, order);

        if (std::abs(price - node->price) < 0.001) {
            node->orders.push(order);
            node->totalVolume += order.volume;
            return node;
        }

        if (price < node->price) node->left = insert(node->left, price, order);
        else node->right = insert(node->right, price, order);

        node->height = 1 + std::max(getHeight(node->left), getHeight(node->right));
        int balance = getBalance(node);

        if (balance > 1 && price < node->left->price) return rotateRight(node);
        if (balance < -1 && price > node->right->price) return rotateLeft(node);
        if (balance > 1 && price > node->left->price) {
            node->left = rotateLeft(node->left);
            return rotateRight(node);
        }
        if (balance < -1 && price < node->right->price) {
            node->right = rotateRight(node->right);
            return rotateLeft(node);
        }
        return node;
    }

    PriceNode* getMinValueNode(PriceNode* node) {
        PriceNode* current = node;
        while (current && current->left != nullptr) current = current->left;
        return current;
    }

    PriceNode* getMaxValueNode(PriceNode* node) {
        PriceNode* current = node;
        while (current && current->right != nullptr) current = current->right;
        return current;
    }

    PriceNode* remove(PriceNode* node, double price) {
        if (!node) return node;

        if (price < node->price) node->left = remove(node->left, price);
        else if (price > node->price) node->right = remove(node->right, price);
        else {
            if (!node->left || !node->right) {
                PriceNode* temp = node->left ? node->left : node->right;
                if (!temp) {
                    delete node;
                    node = nullptr;
                }
                else {
                    *node = *temp;
                    delete temp;
                }
            }
            else {
                PriceNode* temp = getMinValueNode(node->right);
                node->price = temp->price;
                node->orders = temp->orders;
                node->totalVolume = temp->totalVolume;
                node->right = remove(node->right, temp->price);
            }
        }
        if (!node) return node;

        node->height = 1 + std::max(getHeight(node->left), getHeight(node->right));
        int balance = getBalance(node);

        if (balance > 1 && getBalance(node->left) >= 0) return rotateRight(node);
        if (balance > 1 && getBalance(node->left) < 0) {
            node->left = rotateLeft(node->left);
            return rotateRight(node);
        }
        if (balance < -1 && getBalance(node->right) <= 0) return rotateLeft(node);
        if (balance < -1 && getBalance(node->right) > 0) {
            node->right = rotateRight(node->right);
            return rotateLeft(node);
        }
        return node;
    }

    void collectInOrder(PriceNode* node, std::vector<PriceNode*>& list) {
        if (!node) return;
        if (isBuyTree) {
            collectInOrder(node->right, list);
            list.push_back(node);
            collectInOrder(node->left, list);
        }
        else {
            collectInOrder(node->left, list);
            list.push_back(node);
            collectInOrder(node->right, list);
        }
    }

    void clearTree(PriceNode* node) {
        if (!node) return;
        clearTree(node->left);
        clearTree(node->right);
        delete node;
    }

public:
    OrderBookTree(bool buyTree) : root(nullptr), isBuyTree(buyTree) {}
    ~OrderBookTree() { clearTree(root); }

    void addOrder(double price, int vol, int id) {
        root = insert(root, price, { id, vol });
    }

    PriceNode* getBestPrice() {
        if (!root) return nullptr;
        return isBuyTree ? getMaxValueNode(root) : getMinValueNode(root);
    }

    void matchOrPruneBest(int volumeTraded) {
        PriceNode* best = getBestPrice();
        if (!best) return;

        best->totalVolume -= volumeTraded;
        best->orders.front().volume -= volumeTraded;

        if (best->orders.front().volume <= 0) {
            best->orders.pop();
        }
        if (best->orders.empty() || best->totalVolume <= 0) {
            root = remove(root, best->price);
        }
    }

    std::vector<PriceNode*> getSortedNodes() {
        std::vector<PriceNode*> list;
        collectInOrder(root, list);
        return list;
    }
};

int getRandomInt(int min, int max) {
    return min + (rand() % (max - min + 1));
}

// -----------------------------------------------------------------------------
// 2. DIRECTX 11 & WIN32 BOILERPLATE
// -----------------------------------------------------------------------------
static ID3D11Device* g_pd3dDevice = nullptr;
static ID3D11DeviceContext* g_pd3dDeviceContext = nullptr;
static IDXGISwapChain* g_pSwapChain = nullptr;
static ID3D11RenderTargetView* g_mainRenderTargetView = nullptr;

bool CreateDeviceD3D(HWND hWnd) {
    DXGI_SWAP_CHAIN_DESC sd;
    ZeroMemory(&sd, sizeof(sd));
    sd.BufferCount = 2;
    sd.BufferDesc.Width = 0;
    sd.BufferDesc.Height = 0;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hWnd;
    sd.SampleDesc.Count = 1;
    sd.SampleDesc.Quality = 0;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    UINT createDeviceFlags = 0;
    D3D_FEATURE_LEVEL featureLevel;
    const D3D_FEATURE_LEVEL featureLevelArray[2] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0, };
    if (D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, createDeviceFlags, featureLevelArray, 2, D3D11_SDK_VERSION, &sd, &g_pSwapChain, &g_pd3dDevice, &featureLevel, &g_pd3dDeviceContext) != S_OK)
        return false;

    ID3D11Texture2D* pBackBuffer;
    g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&pBackBuffer));
    g_pd3dDevice->CreateRenderTargetView(pBackBuffer, nullptr, &g_mainRenderTargetView);
    pBackBuffer->Release();
    return true;
}

void CleanupDeviceD3D() {
    if (g_mainRenderTargetView) { g_mainRenderTargetView->Release(); g_mainRenderTargetView = nullptr; }
    if (g_pSwapChain) { g_pSwapChain->Release(); g_pSwapChain = nullptr; }
    if (g_pd3dDeviceContext) { g_pd3dDeviceContext->Release(); g_pd3dDeviceContext = nullptr; }
    if (g_pd3dDevice) { g_pd3dDevice->Release(); g_pd3dDevice = nullptr; }
}

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam))
        return true;
    switch (msg) {
    case WM_SIZE:
        if (g_pd3dDevice != nullptr && wParam != SIZE_MINIMIZED) {
            if (g_mainRenderTargetView) { g_mainRenderTargetView->Release(); g_mainRenderTargetView = nullptr; }
            g_pSwapChain->ResizeBuffers(0, (UINT)LOWORD(lParam), (UINT)HIWORD(lParam), DXGI_FORMAT_UNKNOWN, 0);
            ID3D11Texture2D* pBackBuffer;
            g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&pBackBuffer));
            g_pd3dDevice->CreateRenderTargetView(pBackBuffer, nullptr, &g_mainRenderTargetView);
            pBackBuffer->Release();
        }
        return 0;
    case WM_SYSCOMMAND:
        if ((wParam & 0xfff0) == SC_KEYMENU) return 0;
        break;
    case WM_DESTROY:
        ::PostQuitMessage(0);
        return 0;
    }
    return ::DefWindowProcW(hWnd, msg, wParam, lParam);
}

// -----------------------------------------------------------------------------
// 3. MAIN APPLICATION ENTRY POINT
// -----------------------------------------------------------------------------
int main(int, char**) {
    // Create application window
    WNDCLASSEXW wc = { sizeof(wc), CS_CLASSDC, WndProc, 0L, 0L, GetModuleHandle(nullptr), nullptr, nullptr, nullptr, nullptr, L"ImGui Example", nullptr };
    ::RegisterClassExW(&wc);
    HWND hwnd = ::CreateWindowW(wc.lpszClassName, L"DSA Core: Dynamic AVL Matching Engine (DX11)", WS_OVERLAPPEDWINDOW, 100, 100, 1100, 750, nullptr, nullptr, wc.hInstance, nullptr);

    if (!CreateDeviceD3D(hwnd)) {
        CleanupDeviceD3D();
        ::UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return 1;
    }

    ::ShowWindow(hwnd, SW_SHOWDEFAULT);
    ::UpdateWindow(hwnd);

    // Setup Dear ImGui context
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO(); (void)io;
    ImGui::StyleColorsDark();

    // Setup Platform/Renderer backends
    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(g_pd3dDevice, g_pd3dDeviceContext);

    // Initialize Order Book & State
    OrderBookTree bidTree(true);
    OrderBookTree askTree(false);
    std::vector<std::string> tradeTicker;
    int orderIdCounter = 5000;

    for (int i = 0; i < 5; ++i) {
        bidTree.addOrder(99.00 - (i * 1.00), 50 + (i * 15), orderIdCounter++);
        askTree.addOrder(101.00 + (i * 1.00), 40 + (i * 20), orderIdCounter++);
    }

    bool done = false;
    while (!done) {
        MSG msg;
        while (::PeekMessage(&msg, nullptr, 0U, 0U, PM_REMOVE)) {
            ::TranslateMessage(&msg);
            ::DispatchMessage(&msg);
            if (msg.message == WM_QUIT)
                done = true;
        }
        if (done) break;

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGuiWindowFlags window_flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus;

        ImGui::Begin("MainTerminal", nullptr, window_flags);

        bool addBid = ImGui::Button("Add Resting Bid [B]") || ImGui::IsKeyPressed(ImGuiKey_B);
        ImGui::SameLine();
        bool addAsk = ImGui::Button("Add Resting Ask [S]") || ImGui::IsKeyPressed(ImGuiKey_S);
        ImGui::SameLine();
        bool forceMatch = ImGui::Button("Force Match [ENTER]") || ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyDown(ImGuiKey_Space);

        if (addBid) {
            double randPrice = 95.00 + (getRandomInt(0, 80) * 0.05);
            bidTree.addOrder(randPrice, getRandomInt(20, 150), orderIdCounter++);
        }
        if (addAsk) {
            double randPrice = 100.50 + (getRandomInt(0, 80) * 0.05);
            askTree.addOrder(randPrice, getRandomInt(20, 150), orderIdCounter++);
        }
        if (forceMatch) {
            if (getRandomInt(0, 1) == 0) {
                bidTree.addOrder(101.50, getRandomInt(30, 80), orderIdCounter++);
            }
            else {
                askTree.addOrder(98.50, getRandomInt(30, 80), orderIdCounter++);
            }
        }

        while (true) {
            PriceNode* highestBid = bidTree.getBestPrice();
            PriceNode* lowestAsk = askTree.getBestPrice();

            if (highestBid && lowestAsk && highestBid->price >= lowestAsk->price) {
                int tradeVol = std::min(highestBid->totalVolume, lowestAsk->totalVolume);
                double executionPrice = lowestAsk->price;

                std::stringstream ss;
                ss << "MATCHED: " << tradeVol << " units @ $" << std::fixed << std::setprecision(2) << executionPrice;
                tradeTicker.insert(tradeTicker.begin(), ss.str());
                if (tradeTicker.size() > 50) tradeTicker.pop_back();

                bidTree.matchOrPruneBest(tradeVol);
                askTree.matchOrPruneBest(tradeVol);
            }
            else {
                break;
            }
        }

        ImGui::Separator();
        PriceNode* topBid = bidTree.getBestPrice();
        PriceNode* topAsk = askTree.getBestPrice();
        if (topBid && topAsk) {
            double spread = topAsk->price - topBid->price;
            ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.0f, 1.0f), "CURRENT SPREAD: $%.2f", spread);
        }
        else {
            ImGui::TextColored(ImVec4(0.5f, 0.5f, 0.5f, 1.0f), "CURRENT SPREAD: LOCKED (INSUFFICIENT LIQUIDITY)");
        }
        ImGui::Separator();

        if (ImGui::BeginTable("MainLayout", 3, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV)) {
            ImGui::TableNextColumn();

            ImGui::TextColored(ImVec4(0.2f, 1.0f, 0.2f, 1.0f), "BID LIQUIDITY (BUY)");
            if (ImGui::BeginTable("BidsTable", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY, ImVec2(0, -1))) {
                ImGui::TableSetupColumn("Price", ImGuiTableColumnFlags_WidthFixed, 80.0f);
                ImGui::TableSetupColumn("Volume", ImGuiTableColumnFlags_WidthFixed, 60.0f);
                ImGui::TableSetupColumn("Depth");
                ImGui::TableHeadersRow();

                std::vector<PriceNode*> bids = bidTree.getSortedNodes();
                for (PriceNode* node : bids) {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextColored(ImVec4(0.2f, 1.0f, 0.2f, 1.0f), "$%.2f", node->price);
                    ImGui::TableNextColumn();
                    ImGui::Text("%d", node->totalVolume);
                    ImGui::TableNextColumn();

                    float ratio = std::min((float)node->totalVolume / 500.0f, 1.0f);
                    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.0f, 0.8f, 0.0f, 0.4f));
                    ImGui::ProgressBar(ratio, ImVec2(-1, 16), "");
                    ImGui::PopStyleColor();
                }
                ImGui::EndTable();
            }

            ImGui::TableNextColumn();

            ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "ASK LIQUIDITY (SELL)");
            if (ImGui::BeginTable("AsksTable", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY, ImVec2(0, -1))) {
                ImGui::TableSetupColumn("Price", ImGuiTableColumnFlags_WidthFixed, 80.0f);
                ImGui::TableSetupColumn("Volume", ImGuiTableColumnFlags_WidthFixed, 60.0f);
                ImGui::TableSetupColumn("Depth");
                ImGui::TableHeadersRow();

                std::vector<PriceNode*> asks = askTree.getSortedNodes();
                for (PriceNode* node : asks) {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "$%.2f", node->price);
                    ImGui::TableNextColumn();
                    ImGui::Text("%d", node->totalVolume);
                    ImGui::TableNextColumn();

                    float ratio = std::min((float)node->totalVolume / 500.0f, 1.0f);
                    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.8f, 0.0f, 0.0f, 0.4f));
                    ImGui::ProgressBar(ratio, ImVec2(-1, 16), "");
                    ImGui::PopStyleColor();
                }
                ImGui::EndTable();
            }

            ImGui::TableNextColumn();

            ImGui::TextColored(ImVec4(0.8f, 0.4f, 1.0f, 1.0f), "ENGINE TRADE LOG");
            ImGui::BeginChild("TradeLogScroll", ImVec2(0, -1), true);
            for (const std::string& log : tradeTicker) {
                ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.2f, 1.0f), "%s", log.c_str());
            }
            ImGui::EndChild();

            ImGui::EndTable();
        }

        ImGui::End();

        // Render
        ImGui::Render();
        const float clear_color_with_alpha[4] = { 0.08f, 0.08f, 0.10f, 1.0f };
        g_pd3dDeviceContext->OMSetRenderTargets(1, &g_mainRenderTargetView, nullptr);
        g_pd3dDeviceContext->ClearRenderTargetView(g_mainRenderTargetView, clear_color_with_alpha);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        g_pSwapChain->Present(1, 0); // Present with vsync
    }

    // Cleanup
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();

    CleanupDeviceD3D();
    ::DestroyWindow(hwnd);
    ::UnregisterClassW(wc.lpszClassName, wc.hInstance);

    return 0;
}