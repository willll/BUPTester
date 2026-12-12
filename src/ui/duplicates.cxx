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

    /// What breaks an entry's chain, or the save of another name sharing its blocks, in 12 characters.
    static void shortReason(const RawEntry &e, char out[13])
    {
        const char *err = e.chainError;
        if (!err)
            snprintf(out, 13, e.sharedWith[0] ? "w/ %.9s" : "", e.sharedWith);
        else if (strcmp(err, "link to a save") == 0)
            snprintf(out, 13, "->save %u", (unsigned)e.badLink);
        else if (strcmp(err, "link out of range") == 0)
            snprintf(out, 13, "->%u range", (unsigned)e.badLink);
        else if (strcmp(err, "link repeated") == 0)
            snprintf(out, 13, "repeat %u", (unsigned)e.badLink);
        else if (strcmp(err, "length wrong for size") == 0)
            snprintf(out, 13, "len %u/%u", (unsigned)e.info.blocks, (unsigned)e.needed);
        else
            snprintf(out, 13, "list end");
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

    /// Diagnose results, one per listed entry; shared by the diagnose and fix screens.
    static struct
    {
        SaveInfo saves[256];
        bool dup[256];
        const char *state[256];
        int8_t bios[256]; ///< StoreResult of the BIOS read, -1 not tried.
        bool problem[256];
        char why[256][13];
        uint32_t block[256]; ///< First block on the device, 0 when the raw scan didn't see it.
        RepairAction action[256];
        bool canDelete[256]; ///< Raw delete on RAM; on flash only the BIOS delete, which reaches the first entry of a name.
        bool del[256];       ///< Chosen for deletion on the fix screen.
    } diag;

    static const char *actionText(int i)
    {
        return !diag.canDelete[i] && diag.action[i] == RepairAction::Delete ? "can't on flash"
               : diag.del[i]                                                ? "delete"
               : diag.action[i] == RepairAction::Recover                    ? "keep, intact"
                                                                            : "keep";
    }

    /// The fix screen: the entries with a problem and what to do with each. True when something was deleted.
    static bool fixEntries(Device &dev, RawBackup &raw, int n)
    {
        static int rows[256];
        const int Rows = 15;
        int m = 0, cur = 0, top = 0;
        char line[41];
        for (int i = 0; i < n; i++)
            if (diag.problem[i] || diag.action[i] != RepairAction::Keep)
                rows[m++] = i;

        SRL::Debug::PrintClearScreen();
        SRL::Debug::Print(1, 1, "Fix %s", dev.name);
        setColor(Grey);
        SRL::Debug::Print(1, 3, " Save        State  Action");
        SRL::Debug::Print(1, 20, "Delete clears the entry's in-use bit");
        SRL::Debug::Print(1, 21, "like the BIOS; other saves stay safe.");
        SRL::Debug::Print(1, 22, "Copy what you want to keep first.");
        SRL::Debug::Print(1, 27, "A toggle  C apply  B cancel");
        setColor(White);
        while (true)
        {
            int count = 0;
            for (int i = 0; i < n; i++)
                count += diag.del[i];
            top = cur < top ? cur : cur >= top + Rows ? cur - Rows + 1 : top;
            for (int r = 0; r < Rows; r++)
            {
                int k = top + r;
                SRL::Debug::PrintClearLine((uint8_t)(4 + r));
                if (k >= m)
                    continue;
                int i = rows[k];
                char name[12];
                printable(name, (const uint8_t *)diag.saves[i].name, 11);
                snprintf(line, sizeof line, "%c%-11s %-6s %s", k == cur ? '>' : ' ', name, diag.state[i], actionText(i));
                setColor(k == cur ? Yellow : diag.del[i] ? Red : Green);
                SRL::Debug::Print(1, (uint8_t)(4 + r), line);
            }
            setColor(White);
            snprintf(line, sizeof line, "%d entr%s to delete  ", count, count == 1 ? "y" : "ies");
            SRL::Debug::Print(1, 25, line);
            waitFrame();
            if (pressed(Button::Up) && cur > 0)
                cur--;
            if (pressed(Button::Down) && cur < m - 1)
                cur++;
            if (pressed(Button::A) && m > 0 && diag.canDelete[rows[cur]])
                diag.del[rows[cur]] = !diag.del[rows[cur]];
            if (pressed(Button::B))
                return false;
            if (pressed(Button::C) && count > 0)
            {
                snprintf(line, sizeof line, "Delete %d entr%s?", count, count == 1 ? "y" : "ies");
                if (!confirm(line))
                {
                    SRL::Debug::PrintClearLine(23);
                    continue;
                }
                int failed = 0;
                for (int i = 0; i < n; i++)
                {
                    if (!diag.del[i])
                        continue;
                    if (rawWritable(dev))
                    {
                        RawEntry e = {};
                        e.block = diag.block[i];
                        raw.remove(e);
                    }
                    else
                        failed += dev.store->remove(diag.saves[i].name) != StoreResult::Ok;
                }
                dev.store->refresh(); // the BIOS library must re-read the directory
                clearBody();
                snprintf(line, sizeof line, "Deleted %d entr%s", count - failed, count - failed == 1 ? "y" : "ies");
                SRL::Debug::Print(1, 5, line);
                if (failed)
                {
                    setColor(Red);
                    SRL::Debug::Print(1, 6, "%d refused by the BIOS", failed);
                }
                setColor(Grey);
                SRL::Debug::Print(1, 27, "B = back");
                setColor(White);
                waitFor(Button::B);
                return true;
            }
        }
    }

    void runDiagnose(Device &dev)
    {
        static uint8_t data[MaxTransferSize];
        const int Rows = 18;
        StoreStats st;
        char line[41];

        while (true) // checks again after a fix
        {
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
            int n = dev.store->list("", diag.saves, 256);
            n = n < 256 ? n : 256;
            findDuplicates(diag.saves, n, diag.dup);
            sortByName(diag.saves, diag.dup, n); // stable: the k-th entry of a name stays its k-th on the blocks
            RawBackup raw(*dev.raw, st.totalBlocks, st.blockSize);
            int problems = 0;
            uint32_t listed = 0;
            for (int i = 0; i < n; i++)
            {
                SRL::Debug::Print(1, 3, "Checking %d of %d", i + 1, n);
                waitFrame();
                listed += diag.saves[i].blocks;
                // the k-th listed entry of a name is its k-th entry on the blocks: both lists run in block order
                int k = 0;
                for (int j = 0; j < i; j++)
                    k += strcmp(diag.saves[j].name, diag.saves[i].name) == 0;
                RawEntry e[8];
                RepairAction actions[8];
                int found = raw.find(diag.saves[i].name, e, 8);
                found = found < 8 ? found : 8;
                planRepair(raw, e, found, actions);
                bool seen = k < found;
                diag.state[i] = seen ? entryState(e[k]) : "unseen";
                diag.why[i][0] = 0;
                if (seen)
                    shortReason(e[k], diag.why[i]);
                diag.block[i] = seen ? e[k].block : 0;
                diag.action[i] = seen ? actions[k] : RepairAction::Keep;
                diag.canDelete[i] = seen && (rawWritable(dev) || !diag.dup[i]);
                diag.del[i] = diag.canDelete[i] && diag.action[i] == RepairAction::Delete;
                diag.bios[i] = -1;
                if (!diag.dup[i] && diag.saves[i].size <= MaxTransferSize)
                    diag.bios[i] = (int8_t)dev.store->read(diag.saves[i].name, data);
                diag.problem[i] = diag.dup[i] || diag.bios[i] > 0 || !(seen && e[k].intact());
                problems += diag.problem[i];
            }

            uint32_t used = st.totalBlocks - 2 - st.freeBlocks; // blocks 0 and 1 hold the format header
            int cur = 0, top = 0;
            bool recheck = false;
            while (!recheck)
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
                SRL::Debug::Print(1, 5, " Save        BIOS   State  Why");
                SRL::Debug::Print(1, 24, "BIOS: read result, - = duplicate");
                SRL::Debug::Print(1, 25, "Why: ->save n = links to a save's");
                SRL::Debug::Print(1, 26, "block, len found/needed, w/ = shares");
                SRL::Debug::Print(1, 27, problems ? "Up/Down L/R A inspect C fix B back" : "Up/Down L/R  A inspect  B back");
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
                        printable(name, (const uint8_t *)diag.saves[i].name, 11);
                        if (diag.bios[i] < 0)
                            snprintf(result, sizeof result, "%s", diag.dup[i] ? "-" : "big");
                        else
                            snprintf(result, sizeof result, diag.bios[i] ? "err %d" : "ok", diag.bios[i]);
                        snprintf(line, sizeof line, "%c%-11s %-6s %-6s %s", i == cur ? '>' : ' ', name, result, diag.state[i],
                                 diag.dup[i] ? "dup" : diag.why[i]);
                        setColor(i == cur ? Yellow : diag.problem[i] ? Red : White);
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
                        inspectSave(dev, diag.saves[cur]);
                        break; // redraw the page
                    }
                    if (pressed(Button::C) && problems > 0)
                    {
                        recheck = fixEntries(dev, raw, n);
                        break;
                    }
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
