define flash_m4
    set remotetimeout 60
    set architecture armv7e-m
    target remote | $arg0/openocd -c "gdb_port pipe;log_output flash.log" -s $arg0/scripts -f interface/$arg1 -f target/$arg2 -c "reset_config none; init; reset halt"
    load
    compare-sections
    monitor reset halt
end

define flash_m4_run
    set remotetimeout 60
    set architecture armv7e-m
    target remote | $arg0/openocd -c "gdb_port pipe;log_output flash.log" -s $arg0/scripts -f interface/$arg1 -f target/$arg2 -c "reset_config none; init; reset halt"
    load
    compare-sections
    monitor resume
end

define flash_m4_linux
    set remotetimeout 60
    set architecture armv7e-m
    target remote | openocd -c "gdb_port pipe;log_output flash.log" -s $arg0 -f interface/$arg1 -f target/$arg2 -c "reset_config none; init; reset halt"
    load
    compare-sections
    monitor reset halt
end

define flash_m4_run_linux
    set remotetimeout 60
    set architecture armv7e-m
    target remote | openocd -c "gdb_port pipe;log_output flash.log" -s $arg0 -f interface/$arg1 -f target/$arg2 -c "reset_config none; init; reset halt"
    load
    compare-sections
    monitor resume
end
