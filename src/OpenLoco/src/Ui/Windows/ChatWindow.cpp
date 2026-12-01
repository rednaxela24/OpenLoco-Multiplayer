// Multiplayer edition: chat history.
//
// A received line used to show up for half a minute at the top of the screen and was gone.
// This window keeps the last 100 lines of both players (Network::getChatHistory, local only,
// never part of the game state) and has a button to write the next one; the text input
// closes with Enter and sends.

#include "Graphics/Colour.h"
#include "Graphics/ImageIds.h"
#include "Graphics/RenderTarget.h"
#include "Graphics/TextRenderer.h"
#include "Localisation/FormatArguments.hpp"
#include "Localisation/Formatting.h"
#include "Localisation/StringIds.h"
#include "Localisation/StringManager.h"
#include "Network/Network.h"
#include "Objects/InterfaceSkinObject.h"
#include "Objects/ObjectManager.h"
#include "SceneManager.h"
#include "Ui/Widget.h"
#include "Ui/Widgets/ButtonWidget.h"
#include "Ui/Widgets/CaptionWidget.h"
#include "Ui/Widgets/FrameWidget.h"
#include "Ui/Widgets/ImageButtonWidget.h"
#include "Ui/Widgets/PanelWidget.h"
#include "Ui/Widgets/ScrollViewWidget.h"
#include "Ui/WindowManager.h"
#include <algorithm>
#include <cstring>
#include <string>

namespace OpenLoco::Ui::Windows::ChatWindow
{
    static constexpr Ui::Size kWindowSize = { 360, 200 };
    static constexpr uint8_t kRowHeight = 12;

    enum Widx
    {
        frame,
        title,
        close,
        panel,
        scrollview,
        writeButton,
    };

    static constexpr auto _widgets = makeWidgets(
        Widgets::Frame({ 0, 0 }, kWindowSize, WindowColour::primary),
        Widgets::Caption({ 1, 1 }, { kWindowSize.width - 2, 13 }, Widgets::Caption::Style::whiteText, WindowColour::primary, StringIds::chat_window_title),
        Widgets::ImageButton({ kWindowSize.width - 15, 2 }, { 13, 13 }, WindowColour::primary, ImageIds::close_button, StringIds::tooltip_close_window),
        Widgets::Panel({ 0, 15 }, { kWindowSize.width, kWindowSize.height - 15 }, WindowColour::secondary),
        Widgets::ScrollView({ 4, 19 }, { kWindowSize.width - 8, kWindowSize.height - 42 }, WindowColour::secondary, Scrollbars::vertical),
        Widgets::Button({ 4, kWindowSize.height - 19 }, { 160, 14 }, WindowColour::secondary, StringIds::chat_window_write)

    );

    static const WindowEventList& getEvents();

    static void scrollToBottom(Window& self)
    {
        self.rowCount = static_cast<uint16_t>(Network::getChatHistory().size());
        self.initScrollWidgets();
        auto& scroll = self.scrollAreas[0];
        const auto visible = self.widgets[Widx::scrollview].height() - 2;
        scroll.contentOffsetY = std::max(0, self.rowCount * kRowHeight - visible);
        self.invalidate();
    }

    Window* open()
    {
        Window* window = WindowManager::bringToFront(WindowType::chat);
        if (window != nullptr)
        {
            return window;
        }

        window = WindowManager::createWindowCentred(WindowType::chat, kWindowSize, WindowFlags::none, getEvents());
        window->setWidgets(_widgets);
        window->initScrollWidgets();

        auto interface = ObjectManager::get<InterfaceSkinObject>();
        window->setColour(WindowColour::primary, interface->windowTitlebarColour);
        window->setColour(WindowColour::secondary, interface->windowOptionsColour);

        scrollToBottom(*window);
        return window;
    }

    static void prepareDraw(Window& self)
    {
        // New lines arrive while the window is open (Network::addChatLine invalidates it).
        const auto count = static_cast<uint16_t>(Network::getChatHistory().size());
        if (count != self.rowCount)
        {
            scrollToBottom(self);
        }
        self.disabledWidgets = SceneManager::isNetworked() ? 0 : (1ULL << Widx::writeButton);
    }

    static void draw(Window& self, Gfx::DrawingContext& drawingCtx)
    {
        self.draw(drawingCtx);
    }

    static void drawScroll(Window& self, Gfx::DrawingContext& drawingCtx, [[maybe_unused]] const uint32_t scrollIndex)
    {
        const auto& rt = drawingCtx.currentRenderTarget();
        auto tr = Gfx::TextRenderer(drawingCtx);
        const auto colour = self.getColour(WindowColour::secondary);
        drawingCtx.clearSingle(Colours::getShade(colour.c(), 4));

        const auto& history = Network::getChatHistory();
        if (history.empty())
        {
            tr.drawStringLeft(Point(2, 0), colour, StringIds::chat_window_empty);
            return;
        }

        char me[64]{};
        char partner[64]{};
        StringManager::formatString(me, sizeof(me), StringIds::chat_window_me);
        StringManager::formatString(partner, sizeof(partner), StringIds::chat_window_partner);

        auto* buffer = const_cast<char*>(StringManager::getString(StringIds::buffer_2039));
        int32_t y = 0;
        for (const auto& line : history)
        {
            if (y + kRowHeight >= rt.y && y <= rt.y + rt.height)
            {
                std::string text = std::string(line.own ? me : partner) + ": " + line.text;
                const auto len = std::min<size_t>(text.size(), 500);
                std::memcpy(buffer, text.data(), len);
                buffer[len] = '\0';

                FormatArguments args{};
                args.push(StringIds::buffer_2039);
                tr.drawStringLeftClipped(Point(2, y), self.widgets[Widx::scrollview].width() - 16, colour,
                    line.own ? StringIds::black_stringid : StringIds::wcolour2_stringid, args);
            }
            y += kRowHeight;
        }
    }

    static void getScrollSize(Window& self, [[maybe_unused]] uint32_t scrollIndex, [[maybe_unused]] int32_t& scrollWidth, int32_t& scrollHeight)
    {
        scrollHeight = kRowHeight * std::max<int32_t>(1, self.rowCount);
    }

    static void onMouseUp(Window& self, WidgetIndex_t widgetIndex, [[maybe_unused]] const WidgetId id)
    {
        switch (widgetIndex)
        {
            case Widx::close:
                WindowManager::close(&self);
                break;
            case Widx::writeButton:
            {
                auto args = FormatArguments::common();
                args.push(StringIds::the_other_player);
                TextInput::openTextInput(&self, StringIds::chat_title, StringIds::chat_instructions, StringIds::empty, Widx::writeButton, args);
                break;
            }
        }
    }

    static void textInput([[maybe_unused]] Window& self, WidgetIndex_t widgetIndex, [[maybe_unused]] const WidgetId id, const char* input)
    {
        if (widgetIndex == Widx::writeButton && input != nullptr && input[0] != '\0')
        {
            Network::sendChatMessage(input);
        }
    }

    static constexpr WindowEventList kEvents = {
        .onMouseUp = onMouseUp,
        .getScrollSize = getScrollSize,
        .textInput = textInput,
        .prepareDraw = prepareDraw,
        .draw = draw,
        .drawScroll = drawScroll,
    };

    static const WindowEventList& getEvents()
    {
        return kEvents;
    }
}
