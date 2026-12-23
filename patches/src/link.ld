ENTRY(lite_init)
SECTIONS
{
  . = 0x17A700;
  .text : {
    KEEP(*(.text.init))
    KEEP(*(.text.hook))
    KEEP(*(.text.join))
    KEEP(*(.text.sta))
    KEEP(*(.text.led))
    KEEP(*(.text.tz))
    KEEP(*(.text.audio))
    KEEP(*(.text.btn))
    KEEP(*(.text.blink))
    KEEP(*(.text.getf))
    KEEP(*(.text.bjoin))
    KEEP(*(.text.nauto))
    KEEP(*(.text.pinw))
    KEEP(*(.text.gwav))
    *(.text*)
    *(.rodata*)
  }
  /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.ARM.attributes) *(.comment) }
}
