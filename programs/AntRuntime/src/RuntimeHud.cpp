#include "RuntimeHud.h"

#include "Window.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <fstream>
#include <limits>
#include <optional>
#include <string>
#include <utility>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>
#endif

namespace Ant::Game
{
#if defined(_WIN32)
    namespace
    {
        using Microsoft::WRL::ComPtr;

        LRESULT CALLBACK OverlayWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
        {
            switch (message)
            {
            case WM_NCHITTEST:
                return HTTRANSPARENT;
            case WM_MOUSEACTIVATE:
                return MA_NOACTIVATE;
            case WM_ERASEBKGND:
                return TRUE;
            default:
                return DefWindowProcW(window, message, wParam, lParam);
            }
        }

        HWND CreateOverlay(HWND owner)
        {
            constexpr wchar_t WindowClass[] = L"AntRuntime.HudOverlay";
            const HINSTANCE instance = GetModuleHandleW(nullptr);
            WNDCLASSW description{};
            description.lpfnWndProc = OverlayWindowProc;
            description.hInstance = instance;
            description.lpszClassName = WindowClass;
            if (!RegisterClassW(&description) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
                return nullptr;
            return CreateWindowExW(
                WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                WindowClass, L"", WS_POPUP, 0, 0, 1, 1, owner, nullptr, instance, nullptr);
        }

        std::wstring ToWide(std::string_view value)
        {
            if (value.empty())
                return {};
            if (value.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
                return L"\ufffd";
            const int length = static_cast<int>(value.size());
            const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                                                 length, nullptr, 0);
            if (size <= 0)
                return L"\ufffd";
            std::wstring result(static_cast<std::size_t>(size), L'\0');
            if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), length,
                                    result.data(), size) != size)
                return L"\ufffd";
            return result;
        }

        struct HudContent final
        {
            std::string m_Zone;
            std::string m_Objective;
            std::string m_Prompt;
            std::string m_Notice;
            bool m_Paused = false;
            int m_Volume = 100;
            bool m_ShowVolumeToast = false;
        };

        constexpr D2D1_COLOR_F PanelFill{0.022f, 0.050f, 0.057f, 0.89f};
        constexpr D2D1_COLOR_F PanelEdge{0.23f, 0.52f, 0.50f, 0.75f};
        constexpr D2D1_COLOR_F Accent{0.34f, 0.95f, 0.81f, 1.0f};
        constexpr D2D1_COLOR_F StrongText{0.95f, 0.98f, 0.98f, 1.0f};
        constexpr D2D1_COLOR_F SecondaryText{0.76f, 0.88f, 0.88f, 1.0f};
        constexpr D2D1_COLOR_F Warning{1.0f, 0.80f, 0.42f, 1.0f};
        constexpr D2D1_COLOR_F BriefingFill{0.022f, 0.050f, 0.057f, 0.77f};
    } // namespace

    struct RuntimeHud::State final
    {
        HWND m_Render = nullptr;
        HWND m_Owner = nullptr;
        HWND m_Overlay = nullptr;
        HDC m_Memory = nullptr;
        HBITMAP m_Dib = nullptr;
        HGDIOBJ m_OldBitmap = nullptr;
        std::byte* m_Pixels = nullptr;
        ComPtr<ID2D1Factory> m_D2D;
        ComPtr<IDWriteFactory> m_Text;
        ComPtr<IWICImagingFactory> m_Wic;
        ComPtr<IWICBitmap> m_Bitmap;
        ComPtr<ID2D1RenderTarget> m_Target;
        ComPtr<ID2D1SolidColorBrush> m_Brush;
        int m_Width = 0;
        int m_Height = 0;
        UINT m_Dpi = 0;
        POINT m_PresentedPosition{};
        HudContent m_Content;
        std::optional<int> m_LastVolume;
        std::chrono::steady_clock::time_point m_VolumeToastUntil;
        std::uint64_t m_Draws = 0;
        bool m_UninitializeCom = false;
        bool m_HavePixels = false;
        bool m_Visible = false;
        bool m_PresentationDirty = false;

        ~State()
        {
            if (m_Overlay && IsWindow(m_Overlay))
                DestroyWindow(m_Overlay);
            ResetSurface();
            m_Wic.Reset();
            m_Text.Reset();
            m_D2D.Reset();
            if (m_UninitializeCom)
                CoUninitialize();
        }

        void ResetSurface() noexcept
        {
            m_Brush.Reset();
            m_Target.Reset();
            m_Bitmap.Reset();
            if (m_Memory && m_OldBitmap)
                SelectObject(m_Memory, m_OldBitmap);
            if (m_Dib)
                DeleteObject(m_Dib);
            if (m_Memory)
                DeleteDC(m_Memory);
            m_Memory = nullptr;
            m_Dib = nullptr;
            m_OldBitmap = nullptr;
            m_Pixels = nullptr;
            m_HavePixels = false;
        }

        bool Resize(int width, int height, UINT dpi)
        {
            if (m_Target && width == m_Width && height == m_Height && dpi == m_Dpi)
                return true;
            ResetSurface();
            if (width <= 0 || height <= 0 || !m_Wic || !m_D2D || !m_Text)
                return false;
            const auto bytes =
                static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height) * 4;
            if (bytes > std::numeric_limits<UINT>::max() - sizeof(BITMAPV5HEADER))
                return false;
            if (FAILED(m_Wic->CreateBitmap(static_cast<UINT>(width), static_cast<UINT>(height),
                                           GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad,
                                           m_Bitmap.GetAddressOf())))
                return false;
            const auto props = D2D1::RenderTargetProperties(
                D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f,
                96.0f);
            if (FAILED(m_D2D->CreateWicBitmapRenderTarget(m_Bitmap.Get(), props,
                                                          m_Target.GetAddressOf())) ||
                FAILED(m_Target->CreateSolidColorBrush(StrongText, m_Brush.GetAddressOf())))
            {
                ResetSurface();
                return false;
            }
            m_Target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
            BITMAPINFO info{};
            info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth = width;
            info.bmiHeader.biHeight = -height;
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            info.bmiHeader.biCompression = BI_RGB;
            void* pixels = nullptr;
            m_Memory = CreateCompatibleDC(nullptr);
            m_Dib = CreateDIBSection(m_Memory, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
            if (!m_Memory || !m_Dib || !pixels)
            {
                ResetSurface();
                return false;
            }
            m_OldBitmap = SelectObject(m_Memory, m_Dib);
            if (!m_OldBitmap || m_OldBitmap == HGDI_ERROR)
            {
                m_OldBitmap = nullptr;
                ResetSurface();
                return false;
            }
            m_Pixels = static_cast<std::byte*>(pixels);
            m_Width = width;
            m_Height = height;
            m_Dpi = dpi;
            return true;
        }

        void Fill(D2D1_RECT_F rect, D2D1_COLOR_F color)
        {
            m_Brush->SetColor(color);
            m_Target->FillRectangle(rect, m_Brush.Get());
        }

        void Panel(D2D1_RECT_F rect, float edgeWidth)
        {
            Fill(rect, PanelFill);
            m_Brush->SetColor(PanelEdge);
            m_Target->DrawRectangle(rect, m_Brush.Get(), edgeWidth);
        }

        ComPtr<IDWriteTextFormat> MakeTextFormat(float pointSize, DWRITE_FONT_WEIGHT weight)
        {
            ComPtr<IDWriteTextFormat> format;
            if (FAILED(m_Text->CreateTextFormat(
                    L"Microsoft YaHei UI", nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                    DWRITE_FONT_STRETCH_NORMAL, pointSize, L"zh-CN", format.GetAddressOf())))
                return {};
            return format;
        }

        void Text(std::wstring_view text, D2D1_RECT_F rect, float pointSize, D2D1_COLOR_F color,
                  DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL, bool centered = false)
        {
            if (text.empty())
                return;
            auto format = MakeTextFormat(pointSize, weight);
            if (!format)
                return;
            (void)format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            if (centered)
                (void)format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_Brush->SetColor(color);
            m_Target->DrawText(text.data(), static_cast<UINT32>(text.size()), format.Get(), rect,
                               m_Brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP,
                               DWRITE_MEASURING_MODE_NATURAL);
        }

        ComPtr<IDWriteTextLayout> MakeBriefingLine(std::wstring_view text, float pointSize,
                                                 float width, float height, DWRITE_FONT_WEIGHT weight)
        {
            if (text.empty())
                return {};
            auto format = MakeTextFormat(pointSize, weight);
            ComPtr<IDWriteTextLayout> layout;
            if (!format || FAILED(m_Text->CreateTextLayout(text.data(), static_cast<UINT32>(text.size()),
                    format.Get(), width, height, layout.GetAddressOf())))
                return {};
            (void)layout->SetWordWrapping(DWRITE_WORD_WRAPPING_EMERGENCY_BREAK);
            return layout;
        }

        float FitBriefingLine(IDWriteTextLayout* layout, float width, float height)
        {
            if (!layout || height <= 0)
                return 0;
            (void)layout->SetMaxWidth(width);
            (void)layout->SetMaxHeight(height);
            DWRITE_TEXT_METRICS metrics{};
            if (FAILED(layout->GetMetrics(&metrics)))
                return 0;
            if (metrics.height > height)
            {
                ComPtr<IDWriteInlineObject> ellipsis;
                const DWRITE_TRIMMING options{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
                if (SUCCEEDED(m_Text->CreateEllipsisTrimmingSign(layout, ellipsis.GetAddressOf())))
                    (void)layout->SetTrimming(&options, ellipsis.Get());
                return height;
            }
            return std::ceil(metrics.height);
        }

        void DrawBriefing(const HudContent& content, float width, float height, float dpiScale)
        {
            // Keep the gameplay surface proportional to the viewport even on high-DPI monitors.
            const float widthScale = std::clamp(width / 1280.0f, 0.45f, 1.25f);
            const float scale = std::min(dpiScale, 1.22f * widthScale);
            const float offset = 16.0f * scale;
            const float inset = 12.0f * scale;
            const float gap = 3.0f * scale;
            const float maxCardWidth = std::min(430.0f * widthScale, width - 2.0f * offset);
            const float minCardWidth = std::min(330.0f * widthScale, maxCardWidth);
            const float maxTextWidth = maxCardWidth - inset * 2.0f;
            const float maxTextHeight = std::min(height * 0.26f, 188.0f * widthScale) - 2.0f * inset;
            if (maxTextWidth <= 0 || maxTextHeight <= 0)
                return;

            const float titleSize = std::max(16.0f, 22.0f * scale);
            const float objectiveSize = std::max(13.0f, 17.0f * scale);
            auto zone = MakeBriefingLine(ToWide(content.m_Zone), titleSize, maxTextWidth,
                                         maxTextHeight, DWRITE_FONT_WEIGHT_BOLD);
            auto objective = MakeBriefingLine(ToWide(content.m_Objective), objectiveSize,
                                              maxTextWidth, maxTextHeight, DWRITE_FONT_WEIGHT_NORMAL);
            const auto measuredWidth = [](IDWriteTextLayout* layout) {
                DWRITE_TEXT_METRICS metrics{};
                return layout && SUCCEEDED(layout->GetMetrics(&metrics)) ? metrics.width : 0.0f;
            };
            const float desiredWidth = std::max(measuredWidth(zone.Get()), measuredWidth(objective.Get()));
            const float cardWidth = std::clamp(std::ceil(desiredWidth + 2.0f * inset), minCardWidth, maxCardWidth);
            const float textWidth = cardWidth - 2.0f * inset;
            const float zoneBudget = objective ? std::min(maxTextHeight * 0.53f, titleSize * 2.7f) : maxTextHeight;
            const float zoneHeight = FitBriefingLine(zone.Get(), textWidth, zoneBudget);
            const float rowGap = zoneHeight > 0 && objective ? gap : 0.0f;
            const float objectiveHeight = FitBriefingLine(objective.Get(), textWidth, maxTextHeight - zoneHeight - rowGap);
            if (zoneHeight <= 0 && objectiveHeight <= 0)
                return;

            const float cardHeight = inset * 2.0f + zoneHeight + rowGap + objectiveHeight;
            const auto card = D2D1::RectF(offset, offset, offset + cardWidth, offset + cardHeight);
            Fill(card, BriefingFill);
            m_Brush->SetColor(PanelEdge);
            m_Target->DrawRectangle(card, m_Brush.Get(), 1.0f);
            Fill(D2D1::RectF(card.left, card.top, card.left + 2.0f * scale, card.bottom), Accent);
            const float left = card.left + inset;
            const float top = card.top + inset;
            if (zone && zoneHeight > 0)
            {
                m_Brush->SetColor(StrongText);
                m_Target->DrawTextLayout({left, top}, zone.Get(), m_Brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
            if (objective && objectiveHeight > 0)
            {
                m_Brush->SetColor(SecondaryText);
                m_Target->DrawTextLayout({left, top + zoneHeight + rowGap}, objective.Get(), m_Brush.Get(),
                                         D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
        }

        bool Raster(const HudContent& content)
        {
            const float width = static_cast<float>(m_Width);
            const float height = static_cast<float>(m_Height);
            const float scale =
                std::max(0.45f, std::min({m_Dpi / 96.0f, width / 625.0f, height / 390.0f}));
            const float margin = 22.0f * scale;
            const float x = width / 2.0f;
            const float y = height / 2.0f;
            const float textInset = 16.0f * scale;
            m_Target->BeginDraw();
            m_Target->Clear(D2D1::ColorF(0, 0, 0, 0));

            if (!content.m_Paused)
            {
                if (!content.m_Zone.empty() || !content.m_Objective.empty())
                    DrawBriefing(content, width, height, scale);
                const auto reticle = [&](D2D1_COLOR_F color, float lineWidth) {
                    m_Brush->SetColor(color);
                    const float gap = 4.0f * scale, length = 10.0f * scale;
                    m_Target->DrawLine({x - length, y}, {x - gap, y}, m_Brush.Get(), lineWidth);
                    m_Target->DrawLine({x + gap, y}, {x + length, y}, m_Brush.Get(), lineWidth);
                    m_Target->DrawLine({x, y - length}, {x, y - gap}, m_Brush.Get(), lineWidth);
                    m_Target->DrawLine({x, y + gap}, {x, y + length}, m_Brush.Get(), lineWidth);
                };
                reticle(D2D1::ColorF(0, 0, 0, 0.9f), 4.0f * scale);
                reticle(StrongText, 1.7f * scale);
                const float right = width - margin;
                const float bottom = height - margin;
                if (content.m_ShowVolumeToast)
                {
                    const float toastScale = std::min(scale, 1.22f);
                    const auto badge = D2D1::RectF(right - 112.0f * toastScale,
                        bottom - 33.0f * toastScale, right, bottom);
                    const auto volume = std::wstring(L"\u97f3\u91cf  ") + std::to_wstring(content.m_Volume) + L"%";
                    Panel(badge, 1.0f);
                    Text(volume, badge, 15.0f * toastScale, SecondaryText, DWRITE_FONT_WEIGHT_NORMAL, true);
                }

                if (!content.m_Prompt.empty())
                {
                    const float half = std::min((width - 2 * margin) / 2.0f, 245.0f * scale);
                    const auto box =
                        D2D1::RectF(x - half, y + 50.0f * scale, x + half, y + 100.0f * scale);
                    Panel(box, scale);
                    Fill(D2D1::RectF(box.left, box.top, box.right, box.top + 3.0f * scale), Accent);
                    Text(ToWide(content.m_Prompt),
                         D2D1::RectF(box.left + textInset, box.top, box.right - textInset,
                                     box.bottom),
                         18.0f * scale, StrongText, DWRITE_FONT_WEIGHT_SEMI_BOLD, true);
                }
                if (!content.m_Notice.empty())
                {
                    const float noticeRight = std::min(width - 150.0f * scale, margin + 388.0f * scale);
                    const auto box =
                        D2D1::RectF(margin, bottom - 47.0f * scale, noticeRight, bottom);
                    Panel(box, scale);
                    Text(ToWide(content.m_Notice),
                         D2D1::RectF(box.left + textInset, box.top, box.right - textInset,
                                     box.bottom),
                         15.0f * scale, Warning);
                }
            }
            else
            {
                const float pauseScale = std::min(scale, 1.25f);
                const auto volume = std::wstring(L"\u97f3\u91cf  ") + std::to_wstring(content.m_Volume) + L"%";
                Fill(D2D1::RectF(0, 0, width, height), D2D1::ColorF(0.008f, 0.023f, 0.025f, 0.56f));
                const float half = std::min((width - 2 * margin) * 0.5f, 224.0f * pauseScale);
                const auto dialog =
                    D2D1::RectF(x - half, y - 105.0f * pauseScale, x + half, y + 105.0f * pauseScale);
                Panel(dialog, 1.5f * pauseScale);
                Fill(D2D1::RectF(dialog.left, dialog.top, dialog.right, dialog.top + 4.0f * pauseScale),
                     Accent);
                const auto row = [&](float top, float bottom) {
                    return D2D1::RectF(dialog.left + 10.0f * pauseScale, dialog.top + top * pauseScale,
                                       dialog.right - 10.0f * pauseScale, dialog.top + bottom * pauseScale);
                };
                Text(L"\u6682\u505c", row(12, 63), 32.0f * pauseScale, StrongText, DWRITE_FONT_WEIGHT_BOLD, true);
                Text(volume, row(66, 100), 19.0f * pauseScale, Accent, DWRITE_FONT_WEIGHT_SEMI_BOLD, true);
                const float trackLeft = dialog.left + half * 0.18f;
                const float trackRight = dialog.right - half * 0.18f;
                const float trackTop = dialog.top + 105.0f * pauseScale;
                const float trackBottom = trackTop + 5.0f * pauseScale;
                Fill(D2D1::RectF(trackLeft, trackTop, trackRight, trackBottom), PanelEdge);
                Fill(D2D1::RectF(trackLeft, trackTop,
                    trackLeft + (trackRight - trackLeft) * (content.m_Volume / 100.0f), trackBottom), Accent);
                Text(L"WASD \u79fb\u52a8   \u9f20\u6807 \u89c6\u89d2   E / \u5de6\u952e \u4ea4\u4e92",
                     row(128, 159), 15.0f * pauseScale, SecondaryText, DWRITE_FONT_WEIGHT_NORMAL, true);
                Text(L"Esc \u7ee7\u7eed     - / + \u8c03\u6574\u97f3\u91cf", row(164, 194),
                     15.0f * pauseScale, StrongText, DWRITE_FONT_WEIGHT_SEMI_BOLD, true);
            }

            const auto completed = m_Target->EndDraw();
            if (FAILED(completed))
            {
                ResetSurface();
                return false;
            }
            const auto stride = static_cast<UINT>(m_Width) * 4u;
            return SUCCEEDED(m_Bitmap->CopyPixels(nullptr, stride,
                                                  stride * static_cast<UINT>(m_Height),
                                                  reinterpret_cast<BYTE*>(m_Pixels)));
        }

        void Present(POINT position, bool updated)
        {
            m_PresentationDirty |= updated;
            if (!m_Overlay || !IsWindow(m_Overlay) || !IsWindowVisible(m_Render) ||
                IsIconic(m_Owner) || GetForegroundWindow() != m_Owner || !m_HavePixels)
            {
                if (m_Visible && m_Overlay && IsWindow(m_Overlay))
                    ShowWindow(m_Overlay, SW_HIDE);
                m_Visible = false;
                return;
            }
            if (m_Visible && !m_PresentationDirty && position.x == m_PresentedPosition.x &&
                position.y == m_PresentedPosition.y)
                return;
            SIZE size{m_Width, m_Height};
            POINT origin{};
            BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
            if (UpdateLayeredWindow(m_Overlay, nullptr, &position, &size, m_Memory, &origin, 0,
                                    &blend, ULW_ALPHA))
            {
                if (!m_Visible)
                    ShowWindow(m_Overlay, SW_SHOWNOACTIVATE);
                m_Visible = true;
                m_PresentationDirty = false;
                m_PresentedPosition = position;
            }
        }
    };
#else
    struct RuntimeHud::State final
    {
    };
#endif

    RuntimeHud::RuntimeHud() = default;
    RuntimeHud::~RuntimeHud() = default;

    void RuntimeHud::Initialize(Ant::Application::IWindow* window)
    {
        Shutdown();
        m_FinalDrawCount = 0;
#if defined(_WIN32)
        if (!window || !window->IsValid())
            return;
        auto state = std::make_unique<State>();
        state->m_Render = static_cast<HWND>(window->GetRenderNativeHandle());
        if (!state->m_Render || !IsWindow(state->m_Render))
            return;
        state->m_Owner = GetAncestor(state->m_Render, GA_ROOT);
        if (!state->m_Owner)
            state->m_Owner = state->m_Render;
        const auto com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        state->m_UninitializeCom = SUCCEEDED(com);
        if (FAILED(com) && com != RPC_E_CHANGED_MODE)
            return;
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,
                                     state->m_D2D.GetAddressOf())) ||
            FAILED(
                DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                    reinterpret_cast<IUnknown**>(state->m_Text.GetAddressOf()))) ||
            FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(state->m_Wic.GetAddressOf()))))
            return;
        state->m_Overlay = CreateOverlay(state->m_Owner);
        m_State = std::move(state);
#else
        (void)window;
#endif
    }

    void RuntimeHud::Draw(std::string_view zone, std::string_view objective,
                          std::string_view prompt, std::string_view notice, bool paused,
                          float volume)
    {
#if defined(_WIN32)
        if (!m_State || !IsWindow(m_State->m_Render))
            return;
        auto& hud = *m_State;
        RECT client{};
        POINT position{};
        if (!GetClientRect(hud.m_Render, &client) || !ClientToScreen(hud.m_Render, &position))
            return;
        const auto dpi = GetDpiForWindow(hud.m_Render);
        if (!hud.Resize(client.right - client.left, client.bottom - client.top, dpi ? dpi : 96u))
        {
            hud.Present(position, false);
            return;
        }
        const int percent =
            std::isfinite(volume)
                ? static_cast<int>(std::lround(std::clamp(volume, 0.0f, 1.0f) * 100.0f))
                : 0;
        const auto now = std::chrono::steady_clock::now();
        if (paused)
            hud.m_VolumeToastUntil = {};
        else if (hud.m_LastVolume && *hud.m_LastVolume != percent)
            hud.m_VolumeToastUntil = now + std::chrono::milliseconds(1600);
        hud.m_LastVolume = percent;
        const bool showVolumeToast = !paused && now < hud.m_VolumeToastUntil;
        const auto& previous = hud.m_Content;
        const bool changed = !hud.m_HavePixels || previous.m_Zone != zone ||
                             previous.m_Objective != objective || previous.m_Prompt != prompt ||
                             previous.m_Notice != notice || paused != previous.m_Paused ||
                             showVolumeToast != previous.m_ShowVolumeToast ||
                             ((paused || showVolumeToast) && percent != previous.m_Volume);
        if (changed)
        {
            HudContent next{std::string(zone),
                            std::string(objective),
                            std::string(prompt),
                            std::string(notice),
                            paused,
                            percent,
                            showVolumeToast};
            hud.m_HavePixels = hud.Raster(next);
            if (hud.m_HavePixels)
            {
                hud.m_Content = std::move(next);
                ++hud.m_Draws;
            }
        }
        hud.Present(position, changed);
#else
        (void)zone;
        (void)objective;
        (void)prompt;
        (void)notice;
        (void)paused;
        (void)volume;
#endif
    }

    void RuntimeHud::Shutdown() noexcept
    {
        m_FinalDrawCount = DrawCount();
        m_State.reset();
    }

    std::uint64_t RuntimeHud::DrawCount() const noexcept
    {
#if defined(_WIN32)
        return m_State ? m_State->m_Draws : m_FinalDrawCount;
#else
        return 0;
#endif
    }

    bool RuntimeHud::WriteCapture(const std::filesystem::path& path) const
    {
#if defined(_WIN32)
        if (!m_State || !m_State->m_HavePixels || path.empty())
            return false;
        const auto& hud = *m_State;
        static_assert(sizeof(BITMAPFILEHEADER) == 14);
        BITMAPV5HEADER bitmap{};
        bitmap.bV5Size = sizeof(bitmap);
        bitmap.bV5Width = hud.m_Width;
        bitmap.bV5Height = -hud.m_Height;
        bitmap.bV5Planes = 1;
        bitmap.bV5BitCount = 32;
        bitmap.bV5Compression = BI_BITFIELDS;
        bitmap.bV5SizeImage =
            static_cast<DWORD>(hud.m_Width) * static_cast<DWORD>(hud.m_Height) * 4;
        bitmap.bV5RedMask = 0x00ff0000;
        bitmap.bV5GreenMask = 0x0000ff00;
        bitmap.bV5BlueMask = 0x000000ff;
        bitmap.bV5AlphaMask = 0xff000000;
        bitmap.bV5CSType = LCS_sRGB;
        BITMAPFILEHEADER file{};
        file.bfType = 0x4d42;
        file.bfOffBits = sizeof(file) + sizeof(bitmap);
        file.bfSize = file.bfOffBits + bitmap.bV5SizeImage;
        std::ofstream output(path, std::ios::binary);
        output.write(reinterpret_cast<const char*>(&file), sizeof(file));
        output.write(reinterpret_cast<const char*>(&bitmap), sizeof(bitmap));
        output.write(reinterpret_cast<const char*>(hud.m_Pixels), bitmap.bV5SizeImage);
        output.close();
        return static_cast<bool>(output);
#else
        (void)path;
        return false;
#endif
    }
} // namespace Ant::Game
