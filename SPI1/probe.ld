SECTIONS { . = 0x20000800; .text : { *(.start) *(.text*) } ASSERT(. <= 0x20000b00, "RAM") }
