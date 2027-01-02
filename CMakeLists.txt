cmake_minimum_required(VERSION 3.20)
project(study_mikanos LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_compile_options(-Wall -Wextra -Wpedantic)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# Host-side verification & OS data-structure simulation targets are added per chapter
enable_testing()

add_executable(ch00_os_scale_analyzer src/ch00/os_scale_analyzer.cpp)
add_test(NAME test_ch00_os_scale_analyzer COMMAND ch00_os_scale_analyzer)

add_executable(ch00_os_posix_architecture src/ch00/os_posix_architecture.cpp)
add_test(NAME test_ch00_os_posix_architecture COMMAND ch00_os_posix_architecture)

add_executable(ch00_os_build_steps src/ch00/os_build_steps.cpp)
add_test(NAME test_ch00_os_build_steps COMMAND ch00_os_build_steps)

add_executable(ch00_os_debug_strategies src/ch00/os_debug_strategies.cpp)
add_test(NAME test_ch00_os_debug_strategies COMMAND ch00_os_debug_strategies)

add_executable(ch00_os_architecture_roadmap src/ch00/os_architecture_roadmap.cpp)
add_test(NAME test_ch00_os_architecture_roadmap COMMAND ch00_os_architecture_roadmap)

add_executable(ch00_os_chapter0_exercises src/ch00/os_chapter0_exercises.cpp)
add_test(NAME test_ch00_os_chapter0_exercises COMMAND ch00_os_chapter0_exercises)

add_executable(ch01_pe32plus_parser src/ch01/pe32plus_parser.cpp)
add_test(NAME test_ch01_pe32plus_parser COMMAND ch01_pe32plus_parser ../vendor/mikanos-build/day01/bin/hello.efi)

add_executable(ch01_block_device_inspector src/ch01/block_device_inspector.cpp)
add_test(NAME test_ch01_block_device_inspector COMMAND ch01_block_device_inspector --demo)

add_executable(ch01_wsl_environment_inspector src/ch01/wsl_environment_inspector.cpp)
add_test(NAME test_ch01_wsl_environment_inspector COMMAND ch01_wsl_environment_inspector --demo)

add_executable(ch01_qemu_launch_builder src/ch01/qemu_launch_builder.cpp)
add_test(NAME test_ch01_qemu_launch_builder COMMAND ch01_qemu_launch_builder)

add_executable(ch01_boot_sequence_tracer src/ch01/boot_sequence_tracer.cpp)
add_test(NAME test_ch01_boot_sequence_tracer COMMAND ch01_boot_sequence_tracer --test)

add_executable(ch01_binary_mutation_tester src/ch01/binary_mutation_tester.cpp)
add_test(NAME test_ch01_binary_mutation_tester COMMAND ch01_binary_mutation_tester)

add_executable(ch01_bios_uefi_comparator src/ch01/bios_uefi_comparator.cpp)
add_test(NAME test_ch01_bios_uefi_comparator COMMAND ch01_bios_uefi_comparator)

add_executable(ch01_toolchain_inspector src/ch01/toolchain_inspector.cpp)
add_test(NAME test_ch01_toolchain_inspector COMMAND ch01_toolchain_inspector)

add_executable(ch01_uefi_c_hello_analyzer src/ch01/uefi_c_hello_analyzer.cpp)
add_test(NAME test_ch01_uefi_c_hello_analyzer COMMAND ch01_uefi_c_hello_analyzer)

add_executable(ch01_os_chapter1_exercises src/ch01/os_chapter1_exercises.cpp)
add_test(NAME test_ch01_os_chapter1_exercises COMMAND ch01_os_chapter1_exercises)

# Chapter 2
add_executable(ch02_edk2_package_analyzer src/ch02/edk2_package_analyzer.cpp)
add_test(NAME test_ch02_edk2_package_analyzer COMMAND ch02_edk2_package_analyzer)

add_executable(ch02_uefi_hello_world_sim src/ch02/uefi_hello_world_sim.cpp)
add_test(NAME test_ch02_uefi_hello_world_sim COMMAND ch02_uefi_hello_world_sim --test)

add_executable(ch02_main_memory_architecture_sim src/ch02/main_memory_architecture_sim.cpp)
add_test(NAME test_ch02_main_memory_architecture_sim COMMAND ch02_main_memory_architecture_sim --test)

add_executable(ch02_uefi_memory_map_concept_sim src/ch02/uefi_memory_map_concept_sim.cpp)
add_test(NAME test_ch02_uefi_memory_map_concept_sim COMMAND ch02_uefi_memory_map_concept_sim --test)

add_executable(ch02_get_memory_map_sim src/ch02/get_memory_map_sim.cpp)
add_test(NAME test_ch02_get_memory_map_sim COMMAND ch02_get_memory_map_sim --test)

add_executable(ch02_save_memory_map_sim src/ch02/save_memory_map_sim.cpp)
add_test(NAME test_ch02_save_memory_map_sim COMMAND ch02_save_memory_map_sim)

add_executable(ch02_analyze_memory_map_sim src/ch02/analyze_memory_map_sim.cpp)
add_test(NAME test_ch02_analyze_memory_map_sim COMMAND ch02_analyze_memory_map_sim)

add_executable(ch02_pointer_basics_sim src/ch02/pointer_basics_sim.cpp)
add_test(NAME test_ch02_pointer_basics_sim COMMAND ch02_pointer_basics_sim --test)

add_executable(ch02_arrow_operator_sim src/ch02/arrow_operator_sim.cpp)
add_test(NAME test_ch02_arrow_operator_sim COMMAND ch02_arrow_operator_sim --test)

add_executable(ch02_os_chapter2_exercises src/ch02/os_chapter2_exercises.cpp)
add_test(NAME test_ch02_os_chapter2_exercises COMMAND ch02_os_chapter2_exercises --test)

# Chapter 3
add_executable(ch03_qemu_monitor_sim src/ch03/qemu_monitor_sim.cpp)
add_test(NAME test_ch03_qemu_monitor_sim COMMAND ch03_qemu_monitor_sim --test)

add_executable(ch03_registers_sim src/ch03/registers_sim.cpp)
add_test(NAME test_ch03_registers_sim COMMAND ch03_registers_sim --test)

add_executable(ch03_first_kernel_sim src/ch03/first_kernel_sim.cpp)
add_test(NAME test_ch03_first_kernel_sim COMMAND ch03_first_kernel_sim --test)

add_executable(ch03_gop_sim src/ch03/gop_sim.cpp)
add_test(NAME test_ch03_gop_sim COMMAND ch03_gop_sim --test)

add_executable(ch03_kernel_pixel_sim src/ch03/kernel_pixel_sim.cpp)
add_test(NAME test_ch03_kernel_pixel_sim COMMAND ch03_kernel_pixel_sim)

add_executable(ch03_error_handling_sim src/ch03/error_handling_sim.cpp)
add_test(NAME test_ch03_error_handling_sim COMMAND ch03_error_handling_sim)

add_executable(ch03_pointer_assembly_sim src/ch03/pointer_assembly_sim.cpp)
add_test(NAME test_ch03_pointer_assembly_sim COMMAND ch03_pointer_assembly_sim)

add_executable(ch03_os_chapter3_exercises src/ch03/os_chapter3_exercises.cpp)
add_test(NAME test_ch03_os_chapter3_exercises COMMAND ch03_os_chapter3_exercises --test)

# Chapter 4
add_executable(ch04_make_sim src/ch04/make_sim.cpp)
add_test(NAME test_ch04_make_sim COMMAND ch04_make_sim)

add_executable(ch04_drawing_pixels_sim src/ch04/drawing_pixels_sim.cpp)
add_test(NAME test_ch04_drawing_pixels_sim COMMAND ch04_drawing_pixels_sim)

add_executable(ch04_pixel_writer_oop_sim src/ch04/pixel_writer_oop_sim.cpp)
add_test(NAME test_ch04_pixel_writer_oop_sim COMMAND ch04_pixel_writer_oop_sim)

add_executable(ch04_vtable_sim src/ch04/vtable_sim.cpp)
add_test(NAME test_ch04_vtable_sim COMMAND ch04_vtable_sim)

add_executable(ch04_elf_loader_sim src/ch04/elf_loader_sim.cpp)
add_test(NAME test_ch04_elf_loader_sim COMMAND ch04_elf_loader_sim)

add_executable(ch04_os_chapter4_exercises src/ch04/os_chapter4_exercises.cpp)
add_test(NAME test_ch04_os_chapter4_exercises COMMAND ch04_os_chapter4_exercises --test)

add_executable(ch05_font_rendering_sim src/ch05/font_rendering_sim.cpp)
add_test(NAME test_ch05_font_rendering_sim COMMAND ch05_font_rendering_sim)

add_executable(ch05_separate_compilation_sim src/ch05/separate_compilation_sim.cpp)
add_test(NAME test_ch05_separate_compilation_sim COMMAND ch05_separate_compilation_sim)

add_executable(ch05_font_binary_sim src/ch05/font_binary_sim.cpp)
add_test(NAME test_ch05_font_binary_sim COMMAND ch05_font_binary_sim)

add_executable(ch05_string_sprintf_sim src/ch05/string_sprintf_sim.cpp)
add_test(NAME test_ch05_string_sprintf_sim COMMAND ch05_string_sprintf_sim)

add_executable(ch05_console_sim src/ch05/console_sim.cpp)
add_test(NAME test_ch05_console_sim COMMAND ch05_console_sim)

add_executable(ch05_printk_sim src/ch05/printk_sim.cpp)
add_test(NAME test_ch05_printk_sim COMMAND ch05_printk_sim)

add_executable(ch05_os_chapter5_exercises src/ch05/os_chapter5_exercises.cpp)
add_test(NAME test_ch05_os_chapter5_exercises COMMAND ch05_os_chapter5_exercises --test)

# Chapter 6
add_executable(ch06_mouse_cursor_sim src/ch06/mouse_cursor_sim.cpp)
add_test(NAME test_ch06_mouse_cursor_sim COMMAND ch06_mouse_cursor_sim --test)

add_executable(ch06_xhci_arch_sim src/ch06/xhci_arch_sim.cpp)
add_test(NAME test_ch06_xhci_arch_sim COMMAND ch06_xhci_arch_sim --test)

add_executable(ch06_pci_scan_sim src/ch06/pci_scan_sim.cpp)
add_test(NAME test_ch06_pci_scan_sim COMMAND ch06_pci_scan_sim --test)

add_executable(ch06_mouse_polling_sim src/ch06/mouse_polling_sim.cpp)
add_test(NAME test_ch06_mouse_polling_sim COMMAND ch06_mouse_polling_sim --test)

add_executable(ch06_os_chapter6_exercises src/ch06/os_chapter6_exercises.cpp)
add_test(NAME test_ch06_os_chapter6_exercises COMMAND ch06_os_chapter6_exercises --test)

add_executable(ch07_interrupt_concept_sim src/ch07/interrupt_concept_sim.cpp)
add_test(NAME test_ch07_interrupt_concept_sim COMMAND ch07_interrupt_concept_sim)
add_executable(ch07_interrupt_handler_sim src/ch07/interrupt_handler_sim.cpp)
add_test(NAME test_ch07_interrupt_handler_sim COMMAND ch07_interrupt_handler_sim)
add_executable(ch07_interrupt_vector_sim src/ch07/interrupt_vector_sim.cpp)
add_test(NAME test_ch07_interrupt_vector_sim COMMAND ch07_interrupt_vector_sim)

add_executable(ch07_idt_descriptor_sim src/ch07/idt_descriptor_sim.cpp)
add_test(NAME test_ch07_idt_descriptor_sim COMMAND ch07_idt_descriptor_sim)

add_executable(ch07_msi_interrupt_sim src/ch07/msi_interrupt_sim.cpp)
add_test(NAME test_ch07_msi_interrupt_sim COMMAND ch07_msi_interrupt_sim)

add_executable(ch07_interrupt_flow_sim src/ch07/interrupt_flow_sim.cpp)
add_test(NAME test_ch07_interrupt_flow_sim COMMAND ch07_interrupt_flow_sim)

add_executable(ch07_fast_interrupt_sim src/ch07/fast_interrupt_sim.cpp)
add_test(NAME test_ch07_fast_interrupt_sim COMMAND ch07_fast_interrupt_sim)

add_executable(ch07_fifo_filo_sim src/ch07/fifo_filo_sim.cpp)
add_test(NAME test_ch07_fifo_filo_sim COMMAND ch07_fifo_filo_sim)

add_executable(ch07_array_queue_sim src/ch07/array_queue_sim.cpp)
add_test(NAME test_ch07_array_queue_sim COMMAND ch07_array_queue_sim)

add_executable(ch07_event_loop_sim src/ch07/event_loop_sim.cpp)
add_test(NAME test_ch07_event_loop_sim COMMAND ch07_event_loop_sim)

# Chapter 8
add_executable(ch08_memory_role_sim src/ch08/memory_role_sim.cpp)
add_test(NAME test_ch08_memory_role_sim COMMAND ch08_memory_role_sim)

add_executable(ch08_uefi_memmap_sim src/ch08/uefi_memmap_sim.cpp)
add_test(NAME test_ch08_uefi_memmap_sim COMMAND ch08_uefi_memmap_sim --test)

add_executable(ch08_relocate_data_sim src/ch08/relocate_data_sim.cpp)
add_test(NAME test_ch08_relocate_data_sim COMMAND ch08_relocate_data_sim --test)

add_executable(ch08_kernel_stack_sim src/ch08/kernel_stack_sim.cpp)
add_test(NAME test_ch08_kernel_stack_sim COMMAND ch08_kernel_stack_sim --test)

add_executable(ch08_gdt_segmentation_sim src/ch08/gdt_segmentation_sim.cpp)
add_test(NAME test_ch08_gdt_segmentation_sim COMMAND ch08_gdt_segmentation_sim --test)

add_executable(ch08_identity_paging_sim src/ch08/identity_paging_sim.cpp)
add_test(NAME test_ch08_identity_paging_sim COMMAND ch08_identity_paging_sim --test)

add_executable(ch08_bitmap_memory_manager_sim src/ch08/bitmap_memory_manager_sim.cpp)
add_test(NAME test_ch08_bitmap_memory_manager_sim COMMAND ch08_bitmap_memory_manager_sim --test)

add_executable(ch08_os_chapter8_exercises src/ch08/os_chapter8_exercises.cpp)
add_test(NAME test_ch08_os_chapter8_exercises COMMAND ch08_os_chapter8_exercises --test)

add_executable(ch07_os_chapter7_exercises src/ch07/os_chapter7_exercises.cpp)
add_test(NAME test_ch07_os_chapter7_exercises COMMAND ch07_os_chapter7_exercises --test)

add_executable(ch09_layer_intro src/ch09/os_chapter9_layer_intro.cpp)
add_test(NAME test_ch09_layer_intro COMMAND ch09_layer_intro --test)

add_executable(ch09_heap_sbrk src/ch09/os_chapter9_heap_sbrk.cpp)
add_test(NAME test_ch09_heap_sbrk COMMAND ch09_heap_sbrk --test)

add_executable(ch09_window_layer src/ch09/os_chapter9_window_layer.cpp)
add_test(NAME test_ch09_window_layer COMMAND ch09_window_layer)

add_executable(ch09_profiling_compositing src/ch09/os_chapter9_profiling_compositing.cpp)
add_test(NAME test_ch09_profiling_compositing COMMAND ch09_profiling_compositing)

add_executable(ch09_optimizing_layer_redraw src/ch09/os_chapter9_optimizing_layer_redraw.cpp)
add_test(NAME test_ch09_optimizing_layer_redraw COMMAND ch09_optimizing_layer_redraw)

add_executable(ch09_measuring_scroll_time src/ch09/os_chapter9_measuring_scroll_time.cpp)
add_test(NAME test_ch09_measuring_scroll_time COMMAND ch09_measuring_scroll_time)

add_executable(ch09_optimizing_scroll src/ch09/os_chapter9_optimizing_scroll.cpp)
add_test(NAME test_ch09_optimizing_scroll COMMAND ch09_optimizing_scroll)

add_executable(ch09_os_chapter9_exercises src/ch09/os_chapter9_exercises.cpp)
add_test(NAME test_ch09_os_chapter9_exercises COMMAND ch09_os_chapter9_exercises --test)

# Chapter 10
add_executable(ch10_mouse_refactor src/ch10/os_chapter10_mouse_refactor.cpp)
add_test(NAME test_ch10_mouse_refactor COMMAND ch10_mouse_refactor --test)

add_executable(ch10_first_window src/ch10/os_chapter10_first_window.cpp)
add_test(NAME test_ch10_first_window COMMAND ch10_first_window --test)

add_executable(ch10_high_speed_counter src/ch10/os_chapter10_high_speed_counter.cpp)
add_test(NAME test_ch10_high_speed_counter COMMAND ch10_high_speed_counter --test)

add_executable(ch10_partial_draw src/ch10/os_chapter10_partial_draw.cpp)
add_test(NAME test_ch10_partial_draw COMMAND ch10_partial_draw --test)

add_executable(ch10_double_buffering src/ch10/os_chapter10_double_buffering.cpp)
add_test(NAME test_ch10_double_buffering COMMAND ch10_double_buffering)

add_executable(ch10_dragging_windows src/ch10/os_chapter10_dragging_windows.cpp)
add_test(NAME test_ch10_dragging_windows COMMAND ch10_dragging_windows)

add_executable(ch10_draggable_layer src/ch10/os_chapter10_draggable_layer.cpp)
add_test(NAME test_ch10_draggable_layer COMMAND ch10_draggable_layer)

add_executable(ch10_os_chapter10_exercises src/ch10/os_chapter10_exercises.cpp)
add_test(NAME test_ch10_os_chapter10_exercises COMMAND ch10_os_chapter10_exercises --test)

# Chapter 11
add_executable(ch11_kernel_modularization src/ch11/os_chapter11_kernel_modularization.cpp)
add_test(NAME test_ch11_kernel_modularization COMMAND ch11_kernel_modularization)

add_executable(ch11_lapic_timer_interrupts src/ch11/os_chapter11_lapic_timer_interrupts.cpp)
add_test(NAME test_ch11_lapic_timer_interrupts COMMAND ch11_lapic_timer_interrupts)

add_executable(ch11_tick_counter_and_volatile src/ch11/os_chapter11_tick_counter_and_volatile.cpp)
add_test(NAME test_ch11_tick_counter_and_volatile COMMAND ch11_tick_counter_and_volatile)

add_executable(ch11_priority_queue_timer src/ch11/os_chapter11_priority_queue_timer.cpp)
add_test(NAME test_ch11_priority_queue_timer COMMAND ch11_priority_queue_timer)

add_executable(ch11_acpi_rsdp src/ch11/os_chapter11_acpi_rsdp.cpp)
add_test(NAME test_ch11_acpi_rsdp COMMAND ch11_acpi_rsdp)

add_executable(ch11_os_chapter11_exercises src/ch11/os_chapter11_exercises.cpp)
add_test(NAME test_ch11_os_chapter11_exercises COMMAND ch11_os_chapter11_exercises --test)

# Chapter 12
add_executable(ch12_locating_acpi_fadt src/ch12/os_chapter12_fadt.cpp)
add_test(NAME test_ch12_locating_acpi_fadt COMMAND ch12_locating_acpi_fadt)

add_executable(ch12_calibrating_lapic_timer src/ch12/os_chapter12_pm_timer.cpp)
add_test(NAME test_ch12_calibrating_lapic_timer COMMAND ch12_calibrating_lapic_timer)

add_executable(ch12_usb_keyboard_driver src/ch12/os_chapter12_keyboard_driver.cpp)
add_test(NAME test_ch12_usb_keyboard_driver COMMAND ch12_usb_keyboard_driver)

add_executable(ch12_modifier_keys src/ch12/os_chapter12_modifier_keys.cpp)
add_test(NAME test_ch12_modifier_keys COMMAND ch12_modifier_keys)

add_executable(ch12_textbox src/ch12/os_chapter12_textbox.cpp)
add_test(NAME test_ch12_textbox COMMAND ch12_textbox)

add_executable(ch12_cursor src/ch12/os_chapter12_cursor.cpp)
add_test(NAME test_ch12_cursor COMMAND ch12_cursor)

add_executable(ch12_os_chapter12_exercises src/ch12/os_chapter12_exercises.cpp)
add_test(NAME test_ch12_os_chapter12_exercises COMMAND ch12_os_chapter12_exercises --test)

add_executable(ch13_multitasking_intro src/ch13/os_chapter13_multitasking_intro.cpp)
add_test(NAME test_ch13_multitasking_intro COMMAND ch13_multitasking_intro)

add_executable(ch13_manual_context_switch src/ch13/os_chapter13_manual_context_switch.cpp)
add_test(NAME test_ch13_manual_context_switch COMMAND ch13_manual_context_switch)

add_executable(ch13_preemptive_multitasking src/ch13/os_chapter13_preemptive_multitasking.cpp)
add_test(NAME test_ch13_preemptive_multitasking COMMAND ch13_preemptive_multitasking)

add_executable(ch13_verifying_concurrent_execution src/ch13/os_chapter13_verifying_concurrent_execution.cpp)
add_test(NAME test_ch13_verifying_concurrent_execution COMMAND ch13_verifying_concurrent_execution)

add_executable(ch13_task_manager src/ch13/os_chapter13_task_manager.cpp)
add_test(NAME test_ch13_task_manager COMMAND ch13_task_manager)

add_executable(ch13_os_chapter13_exercises src/ch13/os_chapter13_exercises.cpp)
add_test(NAME test_ch13_os_chapter13_exercises COMMAND ch13_os_chapter13_exercises --test)

# Chapter 14
add_executable(ch14_task_sleep src/ch14/os_chapter14_task_sleep.cpp)
add_test(NAME test_ch14_task_sleep COMMAND ch14_task_sleep)

add_executable(ch14_per_task_event_queue src/ch14/os_chapter14_per_task_event_queue.cpp)
add_test(NAME test_ch14_per_task_event_queue COMMAND ch14_per_task_event_queue)

add_executable(ch14_benchmark_sleep src/ch14/os_chapter14_benchmark_sleep.cpp)
add_test(NAME test_ch14_benchmark_sleep COMMAND ch14_benchmark_sleep)

add_executable(ch14_priority_scheduling src/ch14/os_chapter14_priority_scheduling.cpp)
add_test(NAME test_ch14_priority_scheduling COMMAND ch14_priority_scheduling)

add_executable(ch14_idle_task src/ch14/os_chapter14_idle_task.cpp)
add_test(NAME test_ch14_idle_task COMMAND ch14_idle_task)

add_executable(ch14_os_chapter14_exercises src/ch14/os_chapter14_exercises.cpp)
add_test(NAME test_ch14_os_chapter14_exercises COMMAND ch14_os_chapter14_exercises --test)

# Chapter 15
add_executable(ch15_layer_message src/ch15/os_chapter15_layer_message.cpp)
add_test(NAME test_ch15_layer_message COMMAND ch15_layer_message)

add_executable(ch15_active_window src/ch15/os_chapter15_active_window.cpp)
add_test(NAME test_ch15_active_window COMMAND ch15_active_window)

add_executable(ch15_terminal_window src/ch15/os_chapter15_terminal_window.cpp)
add_test(NAME test_ch15_terminal_window COMMAND ch15_terminal_window)

add_executable(ch15_partial_redraw src/ch15/os_chapter15_partial_redraw.cpp)
add_test(NAME test_ch15_partial_redraw COMMAND ch15_partial_redraw)

add_executable(ch15_os_chapter15_exercises src/ch15/os_chapter15_exercises.cpp)
add_test(NAME test_ch15_os_chapter15_exercises COMMAND ch15_os_chapter15_exercises --test)

# Chapter 16
add_executable(ch16_key_routing src/ch16/os_chapter16_key_routing.cpp)
add_test(NAME test_ch16_key_routing COMMAND ch16_key_routing)

add_executable(ch16_echo_command src/ch16/os_chapter16_echo_command.cpp)
add_test(NAME test_ch16_echo_command COMMAND ch16_echo_command)

add_executable(ch16_clear_command src/ch16/os_chapter16_clear_command.cpp)
add_test(NAME test_ch16_clear_command COMMAND ch16_clear_command)

add_executable(ch16_lspci_command src/ch16/os_chapter16_lspci_command.cpp)
add_test(NAME test_ch16_lspci_command COMMAND ch16_lspci_command)

add_executable(ch16_command_history src/ch16/os_chapter16_command_history.cpp)
add_test(NAME test_ch16_command_history COMMAND ch16_command_history)

add_executable(ch16_power_saving src/ch16/os_chapter16_power_saving.cpp)
add_test(NAME test_ch16_power_saving COMMAND ch16_power_saving)

add_executable(ch16_os_chapter16_exercises src/ch16/os_chapter16_exercises.cpp)
add_test(NAME test_ch16_os_chapter16_exercises COMMAND ch16_os_chapter16_exercises)

# Chapter 17
add_executable(ch17_fat_intro src/ch17/os_chapter17_fat_intro.cpp)
add_test(NAME test_ch17_fat_intro COMMAND ch17_fat_intro)

add_executable(ch17_fat_bpb src/ch17/os_chapter17_fat_bpb.cpp)
add_test(NAME test_ch17_fat_bpb COMMAND ch17_fat_bpb)

add_executable(ch17_fat_dirent src/ch17/os_chapter17_fat_dirent.cpp)
add_test(NAME test_ch17_fat_dirent COMMAND ch17_fat_dirent)

add_executable(ch17_volume_load src/ch17/os_chapter17_volume_load.cpp)
add_test(NAME test_ch17_volume_load COMMAND ch17_volume_load)

add_executable(ch17_ls_command src/ch17/os_chapter17_ls_command.cpp)
add_test(NAME test_ch17_ls_command COMMAND ch17_ls_command)

add_executable(ch17_os_chapter17_exercises src/ch17/os_chapter17_exercises.cpp)
add_test(NAME test_ch17_os_chapter17_exercises COMMAND ch17_os_chapter17_exercises)

# Chapter 18
add_executable(ch18_fat_chain src/ch18/os_chapter18_fat_chain.cpp)
add_test(NAME test_ch18_fat_chain COMMAND ch18_fat_chain)

add_executable(ch18_first_app src/ch18/os_chapter18_first_app.cpp)
add_test(NAME test_ch18_first_app COMMAND ch18_first_app)

add_executable(ch18_rpn_app src/ch18/os_chapter18_rpn_app.cpp)
add_test(NAME test_ch18_rpn_app COMMAND ch18_rpn_app)

add_executable(ch18_stdlib_link src/ch18/os_chapter18_stdlib_link.cpp)
add_test(NAME test_ch18_stdlib_link COMMAND ch18_stdlib_link)

add_executable(ch18_os_chapter18_exercises src/ch18/os_chapter18_exercises.cpp)
add_test(NAME test_ch18_os_chapter18_exercises COMMAND ch18_os_chapter18_exercises)

# Chapter 19
add_executable(ch19_addr_collision src/ch19/os_chapter19_addr_collision.cpp)
add_test(NAME test_ch19_addr_collision COMMAND ch19_addr_collision)

add_executable(ch19_addr_translation src/ch19/os_chapter19_addr_translation.cpp)
add_test(NAME test_ch19_addr_translation COMMAND ch19_addr_translation)

add_executable(ch19_app_loading_overview src/ch19/os_chapter19_app_loading_overview.cpp)
add_test(NAME test_ch19_app_loading_overview COMMAND ch19_app_loading_overview)

add_executable(ch19_4level_paging src/ch19/os_chapter19_4level_paging.cpp)
add_test(NAME test_ch19_4level_paging COMMAND ch19_4level_paging)

add_executable(ch19_higher_half src/ch19/os_chapter19_higher_half.cpp)
add_test(NAME test_ch19_higher_half COMMAND ch19_higher_half)

add_executable(ch19_elf_load src/ch19/os_chapter19_elf_load.cpp)
add_test(NAME test_ch19_elf_load COMMAND ch19_elf_load)

add_executable(ch19_setup_pagemaps src/ch19/os_chapter19_setup_pagemaps.cpp)
add_test(NAME test_ch19_setup_pagemaps COMMAND ch19_setup_pagemaps)

add_executable(ch19_clean_pagemaps src/ch19/os_chapter19_clean_pagemaps.cpp)
add_test(NAME test_ch19_clean_pagemaps COMMAND ch19_clean_pagemaps)

add_executable(ch19_os_chapter19_exercises src/ch19/os_chapter19_exercises.cpp)
add_test(NAME test_ch19_os_chapter19_exercises COMMAND ch19_os_chapter19_exercises)




























