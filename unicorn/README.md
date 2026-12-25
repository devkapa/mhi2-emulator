# The processor emulation

[Unicorn](https://www.unicorn-engine.org) 2.1.4 with `mhi2.patch`; `sh build.sh <folder>` fetches the source from its GitHub page, checks its SHA-256, applies the patch and builds it. Unicorn and the patch are under the GNU GPL version 2.

What the patch changes, for speed and only while a program uses the new call `uc_budget()`:

- **Block budget.** The translated code counts blocks down by itself. A hook used to be called before every block, only to count.
- **No exit check after each load and store.** A stop asked for by a memory access takes effect at the next block.
- **Pages with code.** A write to a page that may be executed was always slow. Now it is slow only while the page holds translated code, and writes beside that code no longer search for blocks to discard.
- **Exceptions.** Undefined instructions, system calls and aborts enter the guest's own handlers directly, without leaving the emulation.

With an unpatched Unicorn 2.1 the emulator still builds and runs, only more slowly.
