/**
 * @file duplicates.cxx
 * @brief Duplicate cleanup: for each name listed more than once, compare its entries on the raw blocks and remove all but one. Removing clears that entry's "in use" bit, exactly like the BIOS delete; blocks it shares with the kept entry stay in use because the kept entry still lists them.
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
