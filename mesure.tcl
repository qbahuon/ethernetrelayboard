init
halt
wait_halt 2000
verify_image nc1601-diag.bin 0 bin
mww 0x20000074 1
resume
sleep 500
echo "Mesure pendant 6 secondes"
sleep 6000
halt
wait_halt 2000
set state [read_memory 0x20000074 32 1]
set changes [read_memory 0x20000078 32 5]
resume
if {$state != 2} {error "Mesure non armee"}
set port 0
set count 0
foreach mask $changes {
    for {set bit 0} {$bit < 8} {incr bit} {
        if {$mask & (1 << $bit)} {
            echo "Signal observe sur P$port.$bit"
            incr count
        }
    }
    incr port
}
if {$count != 1} {echo "Mesure non concluante"}
shutdown
