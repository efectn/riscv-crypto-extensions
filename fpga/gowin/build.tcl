set constraints_dir [file dirname [file normalize [info script]]]
set_device -name GW2AR-18C GW2AR-LV18QN88C8/I7
add_file fpga_soc_top.v
add_file [file join $constraints_dir tang_nano_20k.cst]
add_file [file join $constraints_dir tang_nano_20k.sdc]
set_option -top_module fpga_soc_top
set_option -output_base_name fpga_soc_top
# S1 and S2 are connected to the MODE pins.
set_option -use_mode_as_gpio 1
set_option -place_option 1
set_option -route_option 1
run all
