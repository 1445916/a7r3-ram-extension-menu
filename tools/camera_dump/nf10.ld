/* Linker script for nf10_dump.c: one code page at 0x10000, bss after it, no discarded sections kept.
 * Used by nf10_backup.py (-Wl,-T). Not for any other target. */
ENTRY(_start)
SECTIONS
{
  . = 0x10000;
  .text : { *(.text._start) *(.text*) *(.rodata*) }
  .bss (NOLOAD) : { *(.bss*) *(COMMON) }
  /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment) *(.note*) *(.ARM.attributes) }
}
