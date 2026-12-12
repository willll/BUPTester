#pragma once
/**
 * @file text.hpp
 * @brief Text-mode helpers shared by the screens: colours, pad, frames, confirmations.
 */
#include <srl.hpp>
#include "../backup_store.hpp"

/** @brief The program's screens and their helpers. */
namespace Ui
{
    /**
     * @brief Text colours.
     *
     * SRL::Debug::Print draws with SRL's ASCII font, coloured by CRAM 16-colour palette 0..7 chosen with
     * ASCII::SetPalette (Debug::PrintColorSet only affects SGL's slPrint). Palette 0 is SRL's white;
     * initColors() fills the others.
     */
    enum Color : uint8_t
    {
        White = 0,  ///< Normal text.
        Red = 1,    ///< Errors, bad cells, placeholders.
        Green = 2,  ///< Success, marked saves.
        Yellow = 3, ///< Cursor, questions.
        Grey = 4,   ///< Hints, inactive items.
    };

    /** @brief A pad button. */
    using Button = SRL::Input::Digital::Button;

    /** @brief SRL font slot holding the katakana. */
    static const uint8_t KanaFont = 1;

    /** @brief Load the colour palettes and the katakana font. Call once after SRL::Core::Initialize. */
    void initColors();
    /** @brief Colour of the next printed text. @param color A Color. */
    void setColor(uint8_t color);
    /** @brief Wait for the next frame; also updates the pad state. */
    void waitFrame();
    /** @brief Whether a button was pressed since the previous frame.
     *  @param button The button.
     *  @return True on the frame it went down. */
    bool pressed(Button button);
    /** @brief Whether a button is held down.
     *  @param button The button.
     *  @return True while it is down. */
    bool held(Button button);
    /** @brief Wait until a button is pressed. @param button The button. */
    void waitFor(Button button);
    /** @brief Clear rows 3 and below. */
    void clearBody();

    /**
     * @brief Print a name or comment, katakana included (bytes 0xA1 to 0xDF, half-width katakana).
     *
     * Stops at NUL; other bytes outside ASCII print as '?'.
     * @param x   Column.
     * @param y   Row.
     * @param in  Source bytes.
     * @param max Most bytes to print.
     */
    void printText(uint8_t x, uint8_t y, const uint8_t *in, int max);

    /**
     * @brief Copy a name or comment for printing in a single line of ASCII.
     *
     * Stops at NUL; bytes the font lacks (katakana) become '?'.
     * @param[out] out Buffer of max + 1 bytes.
     * @param in       Source bytes.
     * @param max      Most bytes to copy.
     */
    void printable(char *out, const uint8_t *in, int max);

    /**
     * @brief Describe a device status.
     * @param status A StoreResult.
     * @return For example "formatted" or "unformatted".
     */
    const char *statusText(StoreResult status);

    /**
     * @brief Warn that all saves on a device will be erased.
     * @param deviceName Device name shown in the warning.
     * @param action     What holding A + C starts, for example "start the test".
     * @return True once A + C are held together, false on B.
     */
    bool confirmErase(const char *deviceName, const char *action);
}
