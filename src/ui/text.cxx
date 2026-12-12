/**
 * @file text.cxx
 * @brief Text-mode helpers shared by the screens.
 */
#include "text.hpp"
#include "kana_glyphs.h"

using SRL::Types::HighColor;

namespace Ui
{
    static SRL::Input::Digital pad(0);

    void initColors()
    {
        const HighColor colors[] = {HighColor(255, 80, 80), HighColor(80, 230, 80), HighColor(255, 230, 60), HighColor(140, 140, 140)};
        for (uint16_t i = 0; i < 4; i++)
        {
            HighColor data[16];
            for (int c = 0; c < 16; c++)
                data[c] = c ? colors[i] : HighColor::Colors::Black; // index 0 is transparent
            SRL::CRAM::SetBankUsedState(i + 1, SRL::CRAM::TextureColorMode::Paletted16, true);
            SRL::CRAM::Palette(SRL::CRAM::TextureColorMode::Paletted16, i + 1).Load(data, 16);
        }

        // Katakana go to font 1, at code - 0x80 (font positions 0x21-0x5F): a font holds 128 characters and
        // SRL prints a byte with the current font only. LoadFontSG takes 8 bpp pixels from character 0x20 on;
        // ink is pixel value 1, like SRL's own font.
        static uint8_t pixels[96 * 64];
        for (int k = 0; k < 63; k++)
            for (int row = 0; row < 8; row++)
                for (int col = 0; col < 8; col++)
                    pixels[(0x21 - 0x20 + k) * 64 + row * 8 + col] = (KanaGlyphs[k][row] >> (7 - col)) & 1;
        SRL::ASCII::LoadFontSG(pixels, KanaFont);
    }

    void setColor(uint8_t color)
    {
        SRL::ASCII::SetPalette(color);
    }

    void waitFrame()
    {
        SRL::Core::Synchronize();
    }

    bool pressed(Button button)
    {
        return pad.WasPressed(button);
    }

    bool held(Button button)
    {
        return pad.IsHeld(button);
    }

    void waitFor(Button button)
    {
        do
            waitFrame();
        while (!pressed(button));
    }

    void clearBody()
    {
        for (uint8_t y = 3; y < 30; y++)
            SRL::Debug::PrintClearLine(y);
    }

    void printText(uint8_t x, uint8_t y, const uint8_t *in, int max)
    {
        char glyph[2] = {0, 0};
        for (int i = 0; i < max && in[i]; i++)
        {
            bool kana = in[i] >= 0xA1 && in[i] <= 0xDF;
            glyph[0] = kana ? (char)(in[i] - 0x80) : in[i] >= 32 && in[i] < 127 ? (char)in[i] : '?';
            SRL::ASCII::SetFont(kana ? KanaFont : 0);
            SRL::ASCII::Print(glyph, (uint8_t)(x + i), y);
        }
        SRL::ASCII::SetFont(0);
    }

    void printable(char *out, const uint8_t *in, int max)
    {
        int i = 0;
        for (; i < max && in[i]; i++)
            out[i] = in[i] >= 32 && in[i] < 127 ? (char)in[i] : '?';
        out[i] = 0;
    }

    const char *statusText(StoreResult status)
    {
        switch (status)
        {
        case StoreResult::Ok: return "formatted";
        case StoreResult::NotConnected: return "not connected";
        case StoreResult::Unformatted: return "unformatted";
        case StoreResult::WriteProtected: return "write protected";
        case StoreResult::Broken: return "broken";
        default: return "error";
        }
    }

    bool confirmErase(const char *deviceName, const char *action)
    {
        clearBody();
        setColor(Red);
        SRL::Debug::Print(1, 6, "WARNING");
        setColor(White);
        SRL::Debug::Print(1, 8, "ALL SAVES ON %s WILL BE ERASED.", deviceName);
        SRL::Debug::Print(1, 10, "Hold A + C to %s", action);
        SRL::Debug::Print(1, 11, "B to go back");
        while (true)
        {
            waitFrame();
            if (held(Button::A) && held(Button::C))
                return true;
            if (pressed(Button::B))
                return false;
        }
    }
}
