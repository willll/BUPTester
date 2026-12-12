/**
 * @file commander.cxx
 * @brief Main screen: two panels (internal | cartridge) listing saves, Norton Commander style.
 */
#include "screens.hpp"
#include "text.hpp"
#include "../bad_blocks.hpp"
#include "../saves.hpp"

namespace Ui
{
    namespace
    {
        const int Rows = 16;
        const int Width = 41; // text columns 1..41 of the 44 at 352x240; the TV crops the right edge
        const int MaxSaves = 256; // shortcut: a panel lists the first 256 saves only, raise it if a device ever holds more

        struct Panel
        {
            Device *dev; // nullptr: no cartridge
            StoreResult status;
            StoreStats stats;
            SaveInfo saves[MaxSaves];
            bool mark[MaxSaves];
            bool dup[MaxSaves];
            int n, cur, top;
            bool truncated;

            bool ready() const { return dev && status == StoreResult::Ok; }

            /// Placeholders protect bad blocks; duplicates can't be addressed by name (see findDuplicates).
            bool selectable(int i) const { return !isPlaceholder(saves[i]) && !dup[i]; }

            void load()
            {
                n = 0;
                truncated = false;
                memset(mark, 0, sizeof mark);
                if (dev && (status = dev->store->stats(stats)) == StoreResult::Ok)
                {
                    int total = dev->store->list("", saves, MaxSaves);
                    n = total < MaxSaves ? total : MaxSaves;
                    truncated = total > MaxSaves;
                }
                findDuplicates(saves, n, dup);
                sortByName(saves, dup, n);
                cur = cur < n ? cur : (n > 0 ? n - 1 : 0);
                top = top < cur ? top : cur;
            }
        };

        void describeFailure(char *out, size_t size, const char *name, const TransferResult &r)
        {
            static const char *const step[] = {"", "", "", "read failed", "write failed", "verify failed", "not deleted"};
            if (r.failed == TransferStep::TooLarge)
                snprintf(out, size, "%s: too large to copy", name);
            else if (r.failed == TransferStep::Write && r.code == StoreResult::NoSpace)
                snprintf(out, size, "%s: not enough free blocks", name);
            else
                snprintf(out, size, "%s: %s (code %d)", name, step[(int)r.failed], (int)r.code);
        }

        class Commander final : public ReplacePrompt
        {
        public:
            void init(Device *devices, int count, const CartProbe &cartProbe)
            {
                panels[0].dev = &devices[0];
                panels[1].dev = count > 1 ? &devices[1] : nullptr;
                probe = &cartProbe;
            }

            void run()
            {
                loadPanels();
                SRL::Debug::PrintClearScreen();
                while (true)
                {
                    draw();
                    waitFrame();
                    handleInput();
                }
            }

            ReplaceAnswer askReplace(const char *name) override
            {
                char question[32];
                snprintf(question, sizeof question, "Replace %s?", name);
                int answer = ask(question, true);
                return answer == 2 ? ReplaceAnswer::All : answer == 1 ? ReplaceAnswer::Yes : ReplaceAnswer::No;
            }

        private:
            Panel panels[2];
            int active;
            const CartProbe *probe;
            char message[Width + 1], detail[Width + 1];
            uint8_t messageColor;

            void loadPanels()
            {
                panels[0].load();
                panels[1].load();
            }

            void setMessage(uint8_t color, const char *text, const char *more = "")
            {
                snprintf(message, sizeof message, "%s", text);
                snprintf(detail, sizeof detail, "%s", more);
                messageColor = color;
            }

            void drawPanel(int pi)
            {
                const Panel &p = panels[pi];
                const uint8_t x = 1 + pi * 21; // two panels of 20 columns, divider at column 21
                char line[24], name[12];

                if (!p.dev)
                    snprintf(line, sizeof line, "%-20s", "Cartridge");
                else
                    snprintf(line, sizeof line, "%-9.9s  %4uKB%s", p.dev->name, (unsigned)(p.dev->size / 1024),
                             p.dev->flashSector ? " fl" : "   ");
                setColor(pi == active ? Yellow : White);
                SRL::Debug::Print(x, 1, line);
                setColor(Grey);
                SRL::Debug::Print(x, 2, "--------------------");
                SRL::Debug::Print(x, 3 + Rows, "--------------------");

                for (int r = 0; r < Rows; r++)
                {
                    int i = p.top + r;
                    if (!p.ready() || i >= p.n)
                    {
                        const char *text = "";
                        if (r == 0)
                            text = !p.dev ? "No cartridge" : !p.ready() ? statusText(p.status) : p.n == 0 ? "No saves" : "";
                        snprintf(line, sizeof line, " %-19s", text);
                        if (!p.dev && r == 1) // what the slot and the BIOS report, to diagnose undetected cartridges
                            snprintf(line, sizeof line, " ID 0x%02X chip %02X  ", probe->id, probe->flashChip);
                        if (!p.dev && r == 2)
                            snprintf(line, sizeof line, " BIOS status %d     ", (int)probe->biosStatus);
                        setColor(p.ready() ? White : Grey);
                    }
                    else
                    {
                        printable(name, (const uint8_t *)p.saves[i].name, 11);
                        // bytes, not blocks: block sizes differ between devices, bytes compare across panels
                        snprintf(line, sizeof line, "%c%-11s %7u", p.dup[i] ? '=' : p.mark[i] ? '*' : ' ', name,
                                 (unsigned)p.saves[i].size);
                        setColor(pi == active && i == p.cur        ? Yellow
                                 : isPlaceholder(p.saves[i])       ? Red
                                 : p.dup[i]                        ? Grey
                                 : p.mark[i]                       ? Green
                                                                   : White);
                    }
                    SRL::Debug::Print(x, 3 + r, line);
                }

                setColor(Grey);
                if (p.ready())
                    snprintf(line, sizeof line, "%u/%u blk free%s     ", (unsigned)p.stats.freeBlocks,
                             (unsigned)p.stats.totalBlocks, p.truncated ? "+" : "");
                else
                    snprintf(line, sizeof line, "%-20s", "");
                SRL::Debug::Print(x, 4 + Rows, line);
                setColor(White);
            }

            void draw()
            {
                char line[Width + 1];
                SRL::Debug::Print(1, 0, "BUPTester - backup memory manager");
                for (uint8_t y = 1; y < 5 + Rows; y++)
                    SRL::Debug::Print(21, y, " ");
                drawPanel(0);
                drawPanel(1);

                const Panel &p = panels[active];
                snprintf(line, sizeof line, "%-41s", "");
                if (p.ready() && p.n > 0)
                {
                    const SaveInfo &s = p.saves[p.cur];
                    SaveDate d = decodeDate(s.date);
                    snprintf(line, sizeof line, "%-10s %6u B %04u-%02u-%02u %02u:%02u", "", (unsigned)s.size,
                             (unsigned)d.year, (unsigned)d.month, (unsigned)d.day, (unsigned)d.hour, (unsigned)d.minute);
                }
                SRL::Debug::Print(1, 22, line);
                if (p.ready() && p.n > 0)
                    printText(1, 22, p.saves[p.cur].comment, 10); // over the blank comment field
                snprintf(line, sizeof line, "%-41s", message);
                setColor(messageColor);
                SRL::Debug::Print(1, 23, line);
                snprintf(line, sizeof line, "%-41s", detail);
                SRL::Debug::Print(1, 24, line);
                setColor(Grey);
                SRL::Debug::Print(1, 25, "A mark  Z all  B copy  C move  Y delete");
                SRL::Debug::Print(1, 26, "X info  START menu  <> panel  L/R page");
                setColor(White);
            }

            /// A yes, B no, C (when allowed) yes to all: returns 1, 0 or 2.
            int ask(const char *question, bool allowAll = false)
            {
                char line[Width + 1];
                snprintf(line, sizeof line, "%s A=yes B=no%s", question, allowAll ? " C=all" : "");
                snprintf(message, sizeof message, "%-41s", line);
                setColor(Yellow);
                SRL::Debug::Print(1, 23, message);
                setColor(White);
                message[0] = 0;
                while (true)
                {
                    waitFrame();
                    if (pressed(Button::A))
                        return 1;
                    if (pressed(Button::B))
                        return 0;
                    if (allowAll && pressed(Button::C))
                        return 2;
                }
            }

            void progress(const char *verb, const char *name, int i, int n)
            {
                char line[Width + 1];
                snprintf(line, sizeof line, "%s %s (%d/%d)", verb, name, i, n);
                snprintf(message, sizeof message, "%-41s", line);
                SRL::Debug::Print(1, 23, message);
                waitFrame();
            }

            /// Marked saves of the active panel, or the one under the cursor.
            int collectTargets(int *idx)
            {
                const Panel &p = panels[active];
                int n = 0;
                for (int i = 0; i < p.n; i++)
                    if (p.mark[i] && p.selectable(i))
                        idx[n++] = i;
                if (n == 0 && p.n > 0 && p.selectable(p.cur))
                    idx[n++] = p.cur;
                return n;
            }

            void transfer(bool move)
            {
                static int idx[MaxSaves];
                Panel &src = panels[active], &dst = panels[1 - active];
                int n = collectTargets(idx);
                char text[41], name[12];
                if (n == 0)
                    return setMessage(Grey, "Nothing to copy (BAD_BLK and = skipped)");
                if (!dst.ready())
                    return setMessage(Red, dst.dev ? "Target device is not formatted" : "No other device");
                snprintf(text, sizeof text, "%s %d save%s?", move ? "Move" : "Copy", n, n > 1 ? "s" : "");
                if (!ask(text))
                    return setMessage(Grey, "Cancelled");

                // the BIOS refuses some entries of an inconsistent directory: fall back to the raw blocks
                RawBackup raw(*src.dev->raw, src.stats.totalBlocks, src.stats.blockSize);
                RawSaveRecovery recovery(raw);
                static char failedNames[MaxSaves][12];
                bool replaceAll = false;
                int done = 0, failed = 0, recovered = 0;
                char firstError[41] = "";
                for (int k = 0; k < n; k++)
                {
                    const SaveInfo &s = src.saves[idx[k]];
                    printable(name, (const uint8_t *)s.name, 11);
                    progress(move ? "Moving" : "Copying", name, k + 1, n);
                    TransferResult r = transferSave(*src.dev->store, *dst.dev->store, s, move, *this, replaceAll, &recovery);
                    recovered += r.recovered && r.failed == TransferStep::None;
                    if (r.failed == TransferStep::None)
                        done++;
                    else if (r.failed != TransferStep::Skipped)
                    {
                        if (!failed)
                            describeFailure(firstError, sizeof firstError, name, r);
                        memcpy(failedNames[failed++], s.name, sizeof s.name);
                    }
                }
                if (recovered)
                    snprintf(text, sizeof text, "%s %d (%d recovered), failed %d", move ? "Moved" : "Copied", done, recovered, failed);
                else
                    snprintf(text, sizeof text, "%s %d, failed %d", move ? "Moved" : "Copied", done, failed);
                setMessage(failed ? Red : Green, text,
                           failed ? firstError : recovered && move ? "Recovered saves stay on the source" : "");
                loadPanels();
                for (int i = 0; i < src.n; i++) // failed saves stay marked, to see them and retry
                    for (int f = 0; f < failed && !src.mark[i]; f++)
                        src.mark[i] = src.selectable(i) && strcmp(src.saves[i].name, failedNames[f]) == 0;
            }

            void deleteSaves()
            {
                static int idx[MaxSaves];
                Panel &p = panels[active];
                int n = collectTargets(idx);
                char text[41];
                if (n == 0)
                    return setMessage(Grey, p.n && isPlaceholder(p.saves[p.cur]) ? "BAD_BLK protects bad blocks: kept"
                                            : p.n && p.dup[p.cur]               ? "Duplicate name: can't delete it safely"
                                                                                : "Nothing to delete");
                snprintf(text, sizeof text, "Delete %d save%s?", n, n > 1 ? "s" : "");
                if (!ask(text))
                    return setMessage(Grey, "Cancelled");
                for (int k = 0; k < n; k++)
                {
                    const char *name = p.saves[idx[k]].name;
                    progress("Deleting", name, k + 1, n);
                    StoreResult r = p.dev->store->remove(name);
                    if (r != StoreResult::Ok)
                    {
                        snprintf(text, sizeof text, "%s: delete failed (code %d)", name, (int)r);
                        setMessage(Red, text);
                        return loadPanels();
                    }
                }
                snprintf(text, sizeof text, "Deleted %d save%s", n, n > 1 ? "s" : "");
                setMessage(Green, text);
                loadPanels();
            }

            void menu()
            {
                Panel &p = panels[active];
                if (!p.dev)
                    return setMessage(Grey, "No cartridge in this panel");
                Device &dev = *p.dev;
                enum Item { Inspect, Diagnose, Check, Format, Details, Size, Back };
                static const char *const labels[] = {"", "Diagnose saves (find corrupted)", "Check memory (test, erases saves)",
                                                     "Format (keeps BAD_BLK)", "Device details", "", "Back"};
                Item items[7];
                int n = 0;
                if (p.cur < p.n)
                    items[n++] = Inspect;
                items[n++] = Diagnose;
                items[n++] = Check;
                items[n++] = Format;
                items[n++] = Details;
                if (dev.sizeUnknown)
                    items[n++] = Size;
                items[n++] = Back;

                int sel = 0;
                SRL::Debug::PrintClearScreen();
                while (true)
                {
                    SRL::Debug::Print(1, 1, "%s menu", dev.name);
                    for (int i = 0; i < n; i++)
                    {
                        char line[Width + 1];
                        if (items[i] == Inspect)
                            snprintf(line, sizeof line, "%c Inspect %-27s", i == sel ? '>' : ' ', p.saves[p.cur].name);
                        else if (items[i] == Size)
                            snprintf(line, sizeof line, "%c Size %4u KB (Left/Right)     ", i == sel ? '>' : ' ',
                                     (unsigned)(dev.size / 1024));
                        else
                            snprintf(line, sizeof line, "%c %-35s", i == sel ? '>' : ' ', labels[items[i]]);
                        setColor(i == sel ? Yellow : White);
                        SRL::Debug::Print(1, 4 + 2 * i, line);
                    }
                    setColor(Grey);
                    SRL::Debug::Print(1, 27, "A/START = select  B = back");
                    setColor(White);
                    waitFrame();
                    if (pressed(Button::Up) && sel > 0)
                        sel--;
                    if (pressed(Button::Down) && sel < n - 1)
                        sel++;
                    if (items[sel] == Size && pressed(Button::Left) && dev.size > 512 * 1024)
                        dev.size /= 2;
                    if (items[sel] == Size && pressed(Button::Right) && dev.size < 4 * 1024 * 1024)
                        dev.size *= 2;
                    if (pressed(Button::B))
                        break;
                    if ((pressed(Button::A) || pressed(Button::START)) && items[sel] != Size)
                    {
                        if (items[sel] == Inspect)
                            inspectSave(dev, p.saves[p.cur]);
                        else if (items[sel] == Diagnose)
                            runDiagnose(dev);
                        else if (items[sel] == Check)
                            runCheck(dev);
                        else if (items[sel] == Format)
                            runFormat(dev);
                        else if (items[sel] == Details)
                            showDetails(dev);
                        break;
                    }
                }
                SRL::Debug::PrintClearScreen();
                setMessage(White, "");
                loadPanels();
            }

            void handleInput()
            {
                Panel &p = panels[active];
                if (pressed(Button::Up) && p.cur > 0)
                    p.cur--;
                if (pressed(Button::Down) && p.cur < p.n - 1)
                    p.cur++;
                if (pressed(Button::L))
                    p.cur = p.cur > Rows ? p.cur - Rows : 0;
                if (pressed(Button::R))
                    p.cur = p.cur + Rows < p.n ? p.cur + Rows : (p.n > 0 ? p.n - 1 : 0);
                if (pressed(Button::Left) || pressed(Button::Right))
                    active = 1 - active;
                if (pressed(Button::A) && p.n > 0)
                {
                    if (p.selectable(p.cur))
                        p.mark[p.cur] = !p.mark[p.cur];
                    if (p.cur < p.n - 1)
                        p.cur++;
                }
                if (pressed(Button::Z))
                {
                    bool any = false; // mark all unless everything is marked already, then clear
                    for (int i = 0; i < p.n; i++)
                        any |= !p.mark[i] && p.selectable(i);
                    for (int i = 0; i < p.n; i++)
                        p.mark[i] = any && p.selectable(i);
                }
                if (pressed(Button::B))
                    transfer(false);
                if (pressed(Button::C))
                    transfer(true);
                if (pressed(Button::Y) && p.ready())
                    deleteSaves();
                if (pressed(Button::X) && p.dev)
                {
                    showDetails(*p.dev);
                    SRL::Debug::PrintClearScreen();
                }
                if (pressed(Button::START))
                    menu();
                Panel &q = panels[active];
                if (q.cur < q.top)
                    q.top = q.cur;
                if (q.cur >= q.top + Rows)
                    q.top = q.cur - Rows + 1;
            }
        };

        Commander commander;
    }

    void runCommander(Device *devices, int count, const CartProbe &probe)
    {
        commander.init(devices, count, probe);
        commander.run();
    }
}
