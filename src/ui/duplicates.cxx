/**
 * @file duplicates.cxx
 * @brief Save diagnosis and inspection, and duplicate cleanup: for each name listed more than once, compare its entries on the raw blocks and remove all but one. Removing clears that entry's "in use" bit, exactly like the BIOS delete; blocks it shares with the kept entry stay in use because the kept entry still lists them.
 */
#include "screens.hpp"
#include "text.hpp"
#include "../saves.hpp"
extern "C" {
#include <string.h>
}

namespace Ui
{
    static const char *entryState(const RawEntry &e)
    {
        return !e.chainOk ? "broken" : e.overwritten ? "reused" : e.sharesSameName ? "shared" : "intact";
    }

    static const char *verdictText(DuplicateVerdict v)
    {
        switch (v)
        {
        case DuplicateVerdict::Identical: return "Identical copies: keep one";
        case DuplicateVerdict::OneIntact: return "Only one entry is intact";
        case DuplicateVerdict::NewestIntact: return "Intact but different: newest";
        default: return "None intact: nothing to recover";
        }
    }

    static bool confirm(const char *question)
    {
        setColor(Yellow);
        SRL::Debug::PrintClearLine(23);
        SRL::Debug::Print(1, 23, "%s A=yes B=no", question);
        setColor(White);
        while (true)
        {
            waitFrame();
            if (pressed(Button::A))
                return true;
            if (pressed(Button::B))
                return false;
        }
    }

    /// One name: show its entries, let the user pick the one to keep. Returns the entries removed, -1 if skipped.
    static int resolveName(RawBackup &raw, const char *name, int k, int names)
    {
        RawEntry e[6];
        int n = raw.find(name, e, 6);
        n = n < 6 ? n : 6;
        if (n < 2)
            return 0;
        DuplicatePlan plan = planDuplicates(raw, e, n);
        int sel = plan.keep >= 0 ? plan.keep : 0;
        char line[41];

        clearBody();
        snprintf(line, sizeof line, "%s  (%d of %d)", name, k, names);
        SRL::Debug::Print(1, 3, line);
        setColor(Grey);
        SRL::Debug::Print(1, 5, " Block Date       Time   Bytes State");
        setColor(plan.verdict == DuplicateVerdict::NoneIntact ? Red : Green);
        SRL::Debug::Print(1, 13, verdictText(plan.verdict));
        setColor(Grey);
        SRL::Debug::Print(1, 15, "Games load the first entry.");
        SRL::Debug::Print(1, 16, "> = kept, the others are removed.");
        SRL::Debug::Print(1, 25, "Up/Down choose the entry to keep");
        SRL::Debug::Print(1, 26, "A remove the others  B skip this name");
        setColor(White);
        while (true)
        {
            for (int i = 0; i < n; i++)
            {
                SaveDate d = decodeDate(e[i].info.date);
                snprintf(line, sizeof line, "%c%5u %04u-%02u-%02u %02u:%02u %6u %-6s", i == sel ? '>' : ' ', (unsigned)e[i].block,
                         (unsigned)d.year, (unsigned)d.month, (unsigned)d.day, (unsigned)d.hour, (unsigned)d.minute,
                         (unsigned)e[i].info.size, entryState(e[i]));
                setColor(i == sel ? Yellow : e[i].intact() ? White : Red);
                SRL::Debug::Print(1, 6 + i, line);
            }
            setColor(White);
            waitFrame();
            if (pressed(Button::Up) && sel > 0)
                sel--;
            if (pressed(Button::Down) && sel < n - 1)
                sel++;
            if (pressed(Button::B))
                return -1;
            if (pressed(Button::A))
            {
                snprintf(line, sizeof line, "Remove %d entr%s?", n - 1, n > 2 ? "ies" : "y");
                if (!confirm(line))
                {
                    SRL::Debug::PrintClearLine(23);
                    continue;
                }
                for (int i = 0; i < n; i++)
                    if (i != sel)
                        raw.remove(e[i]);
                return n - 1;
            }
        }
    }

    void inspectSave(Device &dev, const SaveInfo &save)
    {
        static uint8_t data[MaxTransferSize];
        char line[41];
        StoreStats st;
        SRL::Debug::PrintClearScreen();
        SRL::Debug::Print(1, 1, "Inspect %s", save.name);
        if (dev.store->stats(st) != StoreResult::Ok)
            SRL::Debug::Print(1, 3, "The device is not formatted");
        else
        {
            if (save.size > MaxTransferSize)
                snprintf(line, sizeof line, "BIOS read: not tried (over 32 KB)");
            else
            {
                StoreResult r = dev.store->read(save.name, data);
                snprintf(line, sizeof line, r == StoreResult::Ok ? "BIOS read: OK" : "BIOS read: failed (code %d)", (int)r);
            }
            SRL::Debug::Print(1, 2, line);

            RawBackup raw(*dev.raw, st.totalBlocks, st.blockSize);
            RawEntry e[4];
            int total = raw.find(save.name, e, 4), n = total < 4 ? total : 4;
            for (int i = 0; i < n; i++)
            {
                uint8_t row = (uint8_t)(4 + 5 * i);
                SaveDate d = decodeDate(e[i].info.date);
                setColor(e[i].intact() ? Green : Red);
                snprintf(line, sizeof line, "#%d block %u %04u-%02u-%02u %02u:%02u %s", i + 1, (unsigned)e[i].block,
                         (unsigned)d.year, (unsigned)d.month, (unsigned)d.day, (unsigned)d.hour, (unsigned)d.minute,
                         entryState(e[i]));
                SRL::Debug::Print(1, row, line);
                setColor(White);
                snprintf(line, sizeof line, "  %u bytes: %u blocks, %u found", (unsigned)e[i].info.size, (unsigned)e[i].needed,
                         (unsigned)e[i].info.blocks);
                SRL::Debug::Print(1, row + 1, line);
                if (e[i].chainError && e[i].badLink)
                    snprintf(line, sizeof line, "  %s (%u)", e[i].chainError, (unsigned)e[i].badLink);
                else
                    snprintf(line, sizeof line, "  %s", e[i].chainError ? e[i].chainError : "chain complete");
                SRL::Debug::Print(1, row + 2, line);
                if (e[i].sharedWith[0])
                {
                    d = decodeDate(e[i].sharedDate);
                    snprintf(line, sizeof line, "  %u blk shared with %s", (unsigned)e[i].sharedBlocks, e[i].sharedWith);
                    SRL::Debug::Print(1, row + 3, line);
                    snprintf(line, sizeof line, "  dated %04u-%02u-%02u %02u:%02u", (unsigned)d.year, (unsigned)d.month,
                             (unsigned)d.day, (unsigned)d.hour, (unsigned)d.minute);
                    SRL::Debug::Print(1, row + 4, line);
                }
            }
            snprintf(line, sizeof line, "%d entr%s with this name%s", total, total == 1 ? "y" : "ies", total > 4 ? ", 4 shown" : "");
            SRL::Debug::Print(1, 24, line);
            if (n)
            {
                DuplicatePlan plan = planDuplicates(raw, e, n);
                setColor(plan.verdict == DuplicateVerdict::NoneIntact ? Red : Green);
                SRL::Debug::Print(1, 25, plan.keep < 0 ? "No intact copy" : "Intact copy found: #%d", plan.keep + 1);
            }
        }
        setColor(Grey);
        SRL::Debug::Print(1, 27, "B = back");
        setColor(White);
        waitFor(Button::B);
    }

    void runDiagnose(Device &dev)
    {
        static SaveInfo saves[256];
        static bool dup[256];
        static const char *state[256];
        static int8_t bios[256]; // StoreResult of the BIOS read, -1 not tried
        static bool problem[256];
        static uint8_t data[MaxTransferSize];
        const int Rows = 18;
        StoreStats st;
        char line[41];

        SRL::Debug::PrintClearScreen();
        SRL::Debug::Print(1, 1, "Diagnose %s", dev.name);
        if (dev.store->stats(st) != StoreResult::Ok)
        {
            SRL::Debug::Print(1, 3, "The device is not formatted");
            setColor(Grey);
            SRL::Debug::Print(1, 27, "B = back");
            setColor(White);
            return waitFor(Button::B);
        }
        int n = dev.store->list("", saves, 256);
        n = n < 256 ? n : 256;
        findDuplicates(saves, n, dup);
        RawBackup raw(*dev.raw, st.totalBlocks, st.blockSize);
        int problems = 0;
        uint32_t listed = 0;
        for (int i = 0; i < n; i++)
        {
            SRL::Debug::Print(1, 3, "Checking %d of %d", i + 1, n);
            waitFrame();
            listed += saves[i].blocks;
            // the k-th listed entry of a name is its k-th entry on the blocks: both lists run in block order
            int k = 0;
            for (int j = 0; j < i; j++)
                k += strcmp(saves[j].name, saves[i].name) == 0;
            RawEntry e[8];
            int found = raw.find(saves[i].name, e, 8);
            state[i] = k < found && k < 8 ? entryState(e[k]) : "unseen";
            bios[i] = -1;
            if (!dup[i] && saves[i].size <= MaxTransferSize)
                bios[i] = (int8_t)dev.store->read(saves[i].name, data);
            problem[i] = dup[i] || bios[i] > 0 || !(k < found && k < 8 && e[k].intact());
            problems += problem[i];
        }

        uint32_t used = st.totalBlocks - 2 - st.freeBlocks; // blocks 0 and 1 hold the format header
        int cur = 0, top = 0;
        while (true)
        {
            SRL::Debug::PrintClearScreen();
            SRL::Debug::Print(1, 1, "Diagnose %s", dev.name);
            setColor(problems ? Red : Green);
            snprintf(line, sizeof line, "%d of %d entries have problems", problems, n);
            SRL::Debug::Print(1, 2, line);
            setColor(used == listed ? Green : Red);
            snprintf(line, sizeof line, used == listed ? "Blocks: %u used, as listed" : "Blocks: BIOS %u used, list %u",
                     (unsigned)used, (unsigned)listed);
            SRL::Debug::Print(1, 3, line);
            setColor(Grey);
            SRL::Debug::Print(1, 5, " Save        BIOS   State");
            SRL::Debug::Print(1, 25, "BIOS: read result, - = duplicate");
            SRL::Debug::Print(1, 27, "Up/Down L/R  A inspect  B back");
            setColor(White);

            while (true)
            {
                top = cur < top ? cur : cur >= top + Rows ? cur - Rows + 1 : top;
                for (int r = 0; r < Rows; r++)
                {
                    int i = top + r;
                    SRL::Debug::PrintClearLine((uint8_t)(6 + r));
                    if (i >= n)
                        continue;
                    char name[12], result[7];
                    printable(name, (const uint8_t *)saves[i].name, 11);
                    if (bios[i] < 0)
                        snprintf(result, sizeof result, "%s", dup[i] ? "-" : "big");
                    else
                        snprintf(result, sizeof result, bios[i] ? "err %d" : "ok", bios[i]);
                    snprintf(line, sizeof line, "%c%-11s %-6s %s%s", i == cur ? '>' : ' ', name, result, state[i],
                             dup[i] ? " dup" : "");
                    setColor(i == cur ? Yellow : problem[i] ? Red : White);
                    SRL::Debug::Print(1, (uint8_t)(6 + r), line);
                }
                setColor(White);
                waitFrame();
                if (pressed(Button::Up) && cur > 0)
                    cur--;
                if (pressed(Button::Down) && cur < n - 1)
                    cur++;
                if (pressed(Button::L))
                    cur = cur > Rows ? cur - Rows : 0;
                if (pressed(Button::R))
                    cur = cur + Rows < n ? cur + Rows : (n > 0 ? n - 1 : 0);
                if (pressed(Button::B))
                    return;
                if (pressed(Button::A) && n > 0)
                {
                    inspectSave(dev, saves[cur]);
                    break; // redraw the page
                }
            }
        }
    }

    void runDuplicateCleanup(Device &dev)
    {
        static SaveInfo saves[256];
        static bool dup[256];
        static int first[256];
        StoreStats st;
        int names = 0, removed = 0, skipped = 0;

        SRL::Debug::PrintClearScreen();
        SRL::Debug::Print(1, 1, "Duplicates on %s", dev.name);
        const char *problem = !rawWritable(dev)                              ? "Not possible on flash memory"
                              : dev.store->stats(st) != StoreResult::Ok ? "The device is not formatted"
                                                                        : nullptr;
        if (!problem)
        {
            int n = dev.store->list("", saves, 256);
            n = n < 256 ? n : 256;
            findDuplicates(saves, n, dup);
            for (int i = 0; i < n; i++) // each duplicated name once
            {
                bool repeated = false;
                for (int j = i + 1; j < n && !repeated && !dup[i]; j++)
                    repeated = dup[j] && strcmp(saves[j].name, saves[i].name) == 0;
                if (repeated)
                    first[names++] = i;
            }
            RawBackup raw(*dev.raw, st.totalBlocks, st.blockSize);
            for (int k = 0; k < names; k++)
            {
                int r = resolveName(raw, saves[first[k]].name, k + 1, names);
                r < 0 ? skipped++ : removed += r;
            }
            if (removed)
                dev.store->refresh(); // the BIOS library must re-read the directory
            if (names == 0)
                problem = "No duplicate names";
        }

        clearBody();
        if (problem)
            SRL::Debug::Print(1, 5, problem);
        else
        {
            SRL::Debug::Print(1, 5, "Removed %d entries", removed);
            SRL::Debug::Print(1, 6, "Skipped %d of %d names", skipped, names);
        }
        setColor(Grey);
        SRL::Debug::Print(1, 27, "B = back");
        setColor(White);
        waitFor(Button::B);
    }
}
