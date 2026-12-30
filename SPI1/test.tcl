init
halt
wait_halt 2000
proc probe {} {
    verify_image nc1601-diag.bin 0 bin
    if {([lindex [read_memory 0x50004000 32 1] 0] & 0xff00) != 0xff00} {error "Mode GPIO inattendu"}
    if {([lindex [read_memory 0x50004008 32 1] 0] & 255) != 255} {error "P0 actif"}
    load_image probe.bin 0x20000800 bin
    verify_image probe.bin 0x20000800 bin
    mww 0x20000300 0
    resume 0x20000800
    wait_halt 2000
    set r [read_memory 0x20000300 32 5]
    if {[llength $r] != 5 || [lindex $r 0] != 42} {error "Test incomplet"}
    echo "REVISION [lrange $r 1 2]"
    echo "BANQUES [lrange $r 3 4]"
}
set failed [catch {probe} reason]
if {$failed} {echo "ERREUR $reason"}
reset run
if {$failed} {shutdown error}
shutdown
