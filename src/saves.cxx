/**
 * @file saves.cxx
 * @brief Dates, duplicate names, copy and move.
 */
#include "saves.hpp"
extern "C" {
#include <string.h> // SGL's string.h has no extern "C" of its own
}

static bool isLeap(uint32_t year)
{
    return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

SaveDate decodeDate(uint32_t minutes)
{
    static const uint8_t monthDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    uint32_t days = minutes / 1440, year = 1980, month = 0;
    while (days >= (isLeap(year) ? 366u : 365u))
        days -= isLeap(year++) ? 366 : 365;
    while (days >= monthDays[month] + (month == 1 && isLeap(year) ? 1u : 0u))
        days -= monthDays[month] + (month == 1 && isLeap(year) ? 1 : 0), month++;
    SaveDate d;
    d.year = (uint16_t)year;
    d.month = (uint8_t)(month + 1);
    d.day = (uint8_t)(days + 1);
    d.hour = (uint8_t)(minutes % 1440 / 60);
    d.minute = (uint8_t)(minutes % 60);
    return d;
}

void sortByName(SaveInfo *saves, bool *dup, int n)
{
    for (int i = 1; i < n; i++) // insertion sort: stable, and lists are short
    {
        SaveInfo s = saves[i];
        bool d = dup[i];
        int j = i;
        for (; j > 0 && strcmp(saves[j - 1].name, s.name) > 0; j--)
        {
            saves[j] = saves[j - 1];
            dup[j] = dup[j - 1];
        }
        saves[j] = s;
        dup[j] = d;
    }
}

void findDuplicates(const SaveInfo *saves, int n, bool *dup)
{
    for (int i = 0; i < n; i++)
    {
        dup[i] = false;
        for (int j = 0; j < i && !dup[i]; j++)
            dup[i] = strcmp(saves[i].name, saves[j].name) == 0;
    }
}

TransferResult transferSave(BackupStore &from, BackupStore &to, const SaveInfo &original, bool move, ReplacePrompt &prompt,
                            bool &replaceAll, SaveRecovery *recovery)
{
    static uint8_t data[MaxTransferSize];
    SaveInfo save = original;
    bool fits = save.size <= sizeof data; // a broken entry's size can be garbage: then only recovery can help
    StoreResult r = fits ? from.read(save.name, data) : StoreResult::Broken;
    // the BIOS reads the first entry of a name and can report "ok" on a damaged one: ask recovery either way
    bool recovered = recovery && recovery->recover(original.name, save, data, sizeof data, r == StoreResult::Ok);
    if (r != StoreResult::Ok && !recovered)
        return fits ? TransferResult{TransferStep::Read, r, false} : TransferResult{TransferStep::TooLarge, StoreResult::Ok, false};
    move = move && !recovered;

    r = to.write(save, data, false);
    if (r == StoreResult::Exists)
    {
        ReplaceAnswer answer = replaceAll ? ReplaceAnswer::All : prompt.askReplace(save.name);
        if (answer == ReplaceAnswer::No)
            return {TransferStep::Skipped, r, recovered};
        replaceAll = answer == ReplaceAnswer::All;
        r = to.write(save, data, true);
    }
    if (r != StoreResult::Ok)
        return {TransferStep::Write, r, recovered};
    r = to.verify(save.name, data);
    if (r != StoreResult::Ok)
        return {TransferStep::Verify, r, recovered};
    if (move && (r = from.remove(save.name)) != StoreResult::Ok)
        return {TransferStep::Delete, r, recovered};
    return {TransferStep::None, StoreResult::Ok, recovered};
}
