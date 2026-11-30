/*
 * GCC linker script (hsram_ret1) for ATSAME51J20A
 *
 * Copyright (c) 2026 Microchip Technology Inc. and its subsidiaries
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *   https://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 */

/*------------------------------------------------------------------------------
 *      Linker script for running in internal HSRAM_RET1 on the ATSAME51J20A
 *----------------------------------------------------------------------------*/

OUTPUT_FORMAT("elf32-littlearm", "elf32-littlearm", "elf32-littlearm")
OUTPUT_ARCH(arm)
SEARCH_DIR(.)

/*---------------------- TCM Configuration ----------------------------------
  <h> TCM Configuration
    <o0> TCM Base Address <0x0-0xFFFFFFFF:8>
    <o1> TCM Size (in Bytes) <0x0-0xFFFFFFFF:8>
  </h>
  Override via -Wl,--defsym=__STARTUP_TCM_LENGTH=<size> on the linker command line.
  Set __STARTUP_TCM_LENGTH=0 to disable this TCM region entirely.
  -----------------------------------------------------------------------------*/
__STARTUP_TCM_ORIGIN = DEFINED(__STARTUP_TCM_ORIGIN) ? __STARTUP_TCM_ORIGIN : 0x03000000;
__STARTUP_TCM_LENGTH = DEFINED(__STARTUP_TCM_LENGTH) ? __STARTUP_TCM_LENGTH : 0x1000;

/* Memory Spaces Definitions */
MEMORY
{
    ram (rwx)   : ORIGIN = 0x20000000, LENGTH = 0x00008000 /* ram, 32 KB */
    /* TCM regions — enabled at startup by TCM_Enable() in Reset_Handler */
    tcm (rwx)   : ORIGIN = __STARTUP_TCM_ORIGIN, LENGTH = __STARTUP_TCM_LENGTH
    /* Device configuration memory regions */
    /* Use __attribute__((section(".<section_name>"))) to place data in these regions */
    sw0                  (rw!x)  : ORIGIN = 0x00800080, LENGTH = 0x10
    temp_log             (rw!x)  : ORIGIN = 0x00800100, LENGTH = 0x200
    user_page            (rw!x)  : ORIGIN = 0x00804000, LENGTH = 0x200
}

/* The stack and heap size used by the application. NOTE: you need to adjust according to your application. */
/*--------------------- Stack / Heap Configuration ----------------------------
  <h> Stack / Heap Configuration
    <o0> Stack Size (in Bytes) <0x0-0xFFFFFFFF:8>
    <o1> Heap Size (in Bytes) <0x0-0xFFFFFFFF:8>
  </h>
  -----------------------------------------------------------------------------*/
STACK_SIZE = DEFINED(STACK_SIZE) ? STACK_SIZE : DEFINED(__stack_size__) ? __stack_size__ : 0x0400;
HEAP_SIZE = DEFINED(HEAP_SIZE) ? HEAP_SIZE : DEFINED(__heap_size__) ? __heap_size__ : 0x0200;

/* ARMv8-M stack sealing:
   to use ARMv8-M stack sealing set __STACKSEAL_SIZE to 8 otherwise keep 0
 */
__STACKSEAL_SIZE = DEFINED(__STACKSEAL_SIZE) ? __STACKSEAL_SIZE : 0;

PHDRS
{
    tls       PT_TLS  FLAGS(4);  /* R(4) — initial TLS template block (.tdata + .tbss),
                                     copied into each thread's TLS block by picolibc's
                                     _init_tls(); flags are informational only on a
                                     bare-metal static image (no dynamic loader) */
}

/* Section Definitions */
SECTIONS
{
    .text :
    {
        . = ALIGN(4);
        _sfixed = .;
        KEEP(*(.vectors .vectors.*))
        *(.text .text.* .gnu.linkonce.t.*)
        *(.glue_7t) *(.glue_7)
        *(.rodata .rodata* .gnu.linkonce.r.*)
        *(.got .got.*)
        *(.ARM.extab* .gnu.linkonce.armextab.*)

        /* Support C constructors, and C destructors in both user code
           and the C library. This also provides support for C++ code. */
        . = ALIGN(4);
        KEEP(*(.init))
        . = ALIGN(4);
        __preinit_array_start = .;
        KEEP (*(.preinit_array))
        __preinit_array_end = .;

        . = ALIGN(4);
        __init_array_start = .;
        KEEP (*(SORT(.init_array.*)))
        KEEP (*(.init_array))
        __init_array_end = .;

        . = ALIGN(4);
        KEEP (*crtbegin.o(.ctors))
        KEEP (*(EXCLUDE_FILE (*crtend.o) .ctors))
        KEEP (*(SORT(.ctors.*)))
        KEEP (*crtend.o(.ctors))

        . = ALIGN(4);
        KEEP(*(.fini))

        . = ALIGN(4);
        __fini_array_start = .;
        KEEP (*(.fini_array))
        KEEP (*(SORT(.fini_array.*)))
        __fini_array_end = .;

        KEEP (*crtbegin.o(.dtors))
        KEEP (*(EXCLUDE_FILE (*crtend.o) .dtors))
        KEEP (*(SORT(.dtors.*)))
        KEEP (*crtend.o(.dtors))

        . = ALIGN(4);
        _efixed = .;            /* End of text section */
    } > ram

    . = ALIGN(4);
    /* _etext  : newlib crt0/crt1 uses this as the LMA source address from
     *           which the .data section is copied into RAM at startup.  In
     *           SRAM mode LMA == VMA so no actual copy occurs, but the symbol
     *           must still be defined for compatibility. */
    _etext = .;

    .relocate : AT (_etext)
    {
        . = ALIGN(4);
        /* _srelocate / _erelocate : legacy Microchip/ASF startup files
         *   (startup_*.c shipped in older Atmel Software Framework packs)
         *   iterate between these two symbols to copy .data from flash. */
        _srelocate = .;
        /* __data_start__ / __data_end__ : ARM CMSIS startup and
         *   newlib-nano (nano.specs) startup copy .data between these. */
        __data_start__ = .;
        *(vtable);
        *(.ramfunc .ramfunc.*);
        *(.data .data.*);
        . = ALIGN(4);
        _erelocate = .;
        __data_end__ = .;
    } > ram

    /* Picolibc initial TLS data block (errno and other __thread libc state).
     * Contiguous with .relocate in both flash (LMA) and RAM (VMA) so a single
     * copy loop (driven by __data_start/__data_end/__data_source) initializes
     * both regular .data and the TLS template together, per picolibc's own
     * reference linker script:
     * https://github.com/picolibc/picolibc/blob/036919b76d7124f25f1d82554a06c921708cd4b1/cmake/TC-arm-none-eabi.ld */
    .tdata : AT (LOADADDR(.relocate) + SIZEOF(.relocate))
    {
        . = ALIGN(4);
        *(.tdata .tdata.* .gnu.linkonce.td.*)
    } > ram  :tls

    /* Picolibc / Clang runtime symbol aliases
     *
     * The DFP maps both GCC and CLANG to these linker scripts via the shared
     * GCC+CLANG condition.  The LLVM embedded toolchain ships picolibc as its
     * C runtime instead of newlib.  Picolibc's startup file (crt0.c) and its
     * TLS helper (set_tls.c) expect symbol names that differ from the GNU ld
     * double-underscore convention defined above.  PROVIDE is used so each
     * alias is only emitted when the name is not already defined elsewhere.
     *
     * .data aliases — referenced by picolibc crt0.c:_start():
     *   __data_start  : VMA (run address) of the first byte of .data.
     *                   GNU ld equivalent: __data_start__
     *   __data_source : LMA (load address) from which .data is copied at
     *                   startup.  In SRAM mode this equals __data_start
     *                   because code and data both reside in RAM, but the
     *                   expression is kept consistent with the flash variant.
     *                   GNU ld equivalent: _etext / LOADADDR(.relocate)
     *   __data_size   : Byte length of .data to copy.
     *                   GNU ld equivalent: __data_end__ - __data_start__ */
    PROVIDE(__data_start  = __data_start__);
    PROVIDE(__data_source = LOADADDR(.relocate));

    PROVIDE(__tls_base     = ADDR(.tdata));
    PROVIDE(__tdata_start  = ADDR(.tdata));
    PROVIDE(__tdata_source = LOADADDR(.tdata));
    PROVIDE(__tdata_size   = SIZEOF(.tdata));

    /* Combined .relocate + .tdata copy range, consumed by picolibc crt0's
     * single data-copy loop (distinct from the GNU-style __data_start__/
     * __data_end__ symbols above, which describe .relocate alone and must
     * stay unchanged for non-picolibc/newlib-nano startup compatibility). */
    PROVIDE(__data_end        = __tdata_start + __tdata_size);
    PROVIDE(__data_source_end = __tdata_source + __tdata_size);
    PROVIDE(__data_source_size = __data_source_end - __data_source);
    PROVIDE(__data_size = __data_end - __data_start);
    PROVIDE(__tls_inittls = 0);

    .tbss (NOLOAD) :
    {
        . = ALIGN(4);
        PROVIDE(__tbss_start = .);
        *(.tbss .tbss.* .gnu.linkonce.tb.*)
        *(.tcommon)
        PROVIDE(__tbss_end = .);
    } > ram  :tls

    /* Capture .tbss bounds while processing the output section: linkers may
     * elide an empty NOLOAD section, but picolibc TLS aliases still need the
     * start/end values. */
    PROVIDE(__tbss_offset = __tbss_start - __tdata_start);
    PROVIDE(__tbss_size   = __tbss_end - __tbss_start);
    PROVIDE(__tls_end     = __tbss_end);
    PROVIDE(__tls_size    = __tls_end - __tls_base);
    /* .tdata always survives elision (it is backed by the flash_rw PT_LOAD
     * program header even when empty), so ALIGNOF(.tdata) alone is used as
     * the alignment floor here; ARM32's ABI-mandated minimum TCB offset of
     * 8 bytes (below) covers the common case regardless. */
    PROVIDE(__tls_align   = ALIGNOF(.tdata));

    /* GNU ld does not advance the location counter for a NOLOAD TLS .tbss.
     * This Picolibc-compatible section reserves its extent so .bss cannot
     * overlap it; lld already advances the counter. */
    .tbss_space (NOLOAD) :
    {
        . = ADDR(.tbss) + SIZEOF(.tbss);
    } > ram

    /* __arm32_tls_tcb_offset : Byte offset from the TLS pointer to the
     *   Thread Control Block on ARM32. Must be at least 8 (per the ARM ELF
     *   ABI) but grows to match the actual alignment requirement of the
     *   .tdata/.tbss block so picolibc's _set_tls() places the TCB correctly
     *   for any TLS variable alignment. */
    PROVIDE(__arm32_tls_tcb_offset = MAX(8, __tls_align));

    /* .bss section which is used for uninitialized data */
    .bss (NOLOAD) :
    {
        . = ALIGN(4);
        /* _sbss / _ebss and _szero / _ezero : legacy Microchip/ASF startup
         *   files zero-initialise .bss between these symbols.  Both pairs
         *   refer to the same addresses; _szero/_ezero is an older naming
         *   convention found in pre-2015 Atmel START / ASF packs. */
        _sbss = . ;
        _szero = .;
        /* __bss_start__ / __bss_end__ : ARM CMSIS startup and newlib-nano
         *   startup zero-initialise .bss between these symbols. */
        __bss_start__ = .;
        *(.bss .bss.*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = . ;
        _ezero = .;
        __bss_end__ = .;
    } > ram

    /* .bss aliases — referenced by picolibc crt0.c:_start():
     *   __bss_start : VMA of the first byte of .bss.
     *                 GNU ld equivalent: __bss_start__
     *   __bss_size  : Byte length of .bss to zero-initialise.
     *                 GNU ld equivalent: __bss_end__ - __bss_start__ */
    PROVIDE(__bss_start = __bss_start__);
    PROVIDE(__bss_size  = __bss_end__ - __bss_start__);

    /* .noinit section: allocated in RAM but not part of the loadable image
     * and not zero-initialised at startup. */
    .noinit (NOLOAD) :
    {
        . = ALIGN(4);
        *(.noinit .noinit.*)
    } > ram

    /* .ARM.exidx is sorted, so has to go in its own output section.  */
    PROVIDE_HIDDEN (__exidx_start = .);
    .ARM.exidx :
    {
        *(.ARM.exidx* .gnu.linkonce.armexidx.*)
    } > ram
    PROVIDE_HIDDEN (__exidx_end = .);

    /* Unwind metadata is read-only and belongs with code, not a later config region. */
    .eh_frame_hdr :
    {
        *(.eh_frame_hdr) *(.eh_frame_entry .eh_frame_entry.*)
    } > ram

    .eh_frame :
    {
        *(.eh_frame .eh_frame.*)
    } > ram

    .gcc_except_table :
    {
        *(.gcc_except_table .gcc_except_table.*)
    } > ram

    /* heap section */
    .heap (NOLOAD):
    {
        . = ALIGN(8);
        /* _sheap / _eheap : legacy Microchip/ASF startup files use these to
         *   track the heap region boundaries. */
        _sheap = .;
        /* __end__ : newlib's sbrk() implementation uses this as the initial
         *   heap pointer when growing the heap upward.
         * end      : the standard C symbol for the start of the heap; also
         *   consumed by newlib's sbrk() and by some C++ operator new
         *   implementations. */
        __end__ = .;
        PROVIDE(end = .);
        . = . + HEAP_SIZE;
        . = ALIGN(8);
        _eheap = .;
        /* __HeapLimit : ARM CMSIS startup checks that the heap does not
         *   collide with the stack using this symbol. */
        __HeapLimit = .;
    } > ram

    /* Picolibc heap aliases — referenced by picolibc's sbrk()-based heap
     * allocator, used when the application links malloc/dynamic memory
     * allocation (e.g. CMSIS Driver Validation projects):
     *   __heap_start : VMA of the first byte of the heap (growth base).
     *                  GNU ld equivalent: __end__ / end
     *   __heap_end   : VMA one past the last usable heap byte (growth
     *                  limit / top of the heap region).
     *                  GNU ld equivalent: __HeapLimit */
    PROVIDE(__heap_start = __end__);
    PROVIDE(__heap_end   = __HeapLimit);

    /* Anchor the stack to the physical top of RAM (growing down) so that
     * a stack underflow (excessive pop) faults against the real end of
     * RAM rather than leaving unused RAM above the stack. This matches
     * the placement used by the IAR and XC32 linker scripts and is
     * required to get the full benefit of ARMv8-M stack-limit-register
     * (MSPLIM) based stack protection. __STACKSEAL_SIZE reserves space
     * for the ARMv8-M stack sealing value immediately above the stack
     * when stack sealing is enabled (0 otherwise). */
    . = ORIGIN(ram) + LENGTH(ram) - STACK_SIZE - __STACKSEAL_SIZE;

    /* stack section */
    .stack (NOLOAD):
    {
        . = ALIGN(8);
        /* _sstack / _estack : legacy Microchip/ASF startup files reference
         *   these to locate the stack region. */
        _sstack = .;
        /* __StackLimit / __StackTop : ARM CMSIS startup initialises the
         *   Main Stack Pointer to __StackTop and uses __StackLimit for
         *   optional stack-overflow checking (e.g. MSPLIM on ARMv8-M). */
        __StackLimit = .;
        . = . + STACK_SIZE;
        . = ALIGN(8);
        _estack = .;
        __StackTop = .;
    } > ram

    /* __stack : newlib's _init_signal and some Microchip startup files use
     *   this symbol to initialise the stack pointer.  PROVIDE means it is
     *   only emitted when not already defined by the application. */
    PROVIDE(__stack = __StackTop);

    /* Device configuration sections */
    /* Use __attribute__((section(".<section_name>"))) to place data in these regions */
    .sw0 (NOLOAD) :
    {
        KEEP(*(.sw0 .sw0.*))
    } > sw0
    .temp_log (NOLOAD) :
    {
        KEEP(*(.temp_log .temp_log.*))
    } > temp_log
    .user_page (NOLOAD) :
    {
        KEEP(*(.user_page .user_page.*))
    } > user_page

    . = ALIGN(4);
    _end = . ;
    _ram_end_ = ORIGIN(ram) + LENGTH(ram) - 1 ;
}

/* Verify the combined .relocate + .tdata flash image size matches its RAM
 * footprint. This check is placed here, completely outside the SECTIONS
 * block, because placing an ASSERT() command directly before (or even at
 * the tail end of) a SECTIONS block containing empty NOLOAD sections such
 * as .tbss confuses lld's linker-script parser, causing spurious
 * "symbol not found: .tbss" / syntax errors. Top-level ASSERT commands
 * after the SECTIONS block evaluate cleanly with both lld and GNU ld. */
ASSERT(__data_size == __data_source_size,
       "ERROR: .relocate/.tdata flash size does not match RAM size");
