@ 64-bit (LP64) version of spriteGroupAddrs from asm/macros/sprite_oam.inc
@ (switch_port/scripts/data64.py swaps it in): 8-byte pointers to
@ gMain.spriteGroups[idx]. gMain_spriteGroups is placed with offsetof()
@ (gen_ram_symbols64.py); struct SpriteGroup holds no pointers, so its
@ 0xB8-byte stride is the same as on the GBA.

    .macro spriteGroupAddrs indexes:vararg
        .irp idx,\indexes
            .balign 8
            .8byte gMain_spriteGroups + ((\idx) * 0xB8)
        .endr
    .endm
