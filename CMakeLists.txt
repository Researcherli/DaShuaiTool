cmake_minimum_required(VERSION 3.21)

project(DaSTo VERSION 0.1.25 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets Svg Network SerialPort Core5Compat)

qt_standard_project_setup()

set(DSTO_SOURCES
    main.cpp

    src/app/theme.h
    src/app/theme.cpp
    src/app/icons.h
    src/app/icons.cpp
    src/app/app_icon.h
    src/app/app_icon.cpp

    src/core/module.h
    src/core/module_registry.h
    src/core/module_registry.cpp
    src/core/router.h
    src/core/router.cpp
    src/core/settings_store.h
    src/core/settings_store.cpp
    src/core/update_service.h
    src/core/update_service.cpp
    src/core/charge_usb3_client.h
    src/core/charge_usb3_client.cpp
    src/core/charge_cdc_client.h
    src/core/charge_cdc_client.cpp
    src/core/firmware_image.h
    src/core/firmware_image.cpp
    src/core/upgrade_protocol.h
    src/core/upgrade_protocol.cpp
    src/core/device_upgrade_controller.h
    src/core/device_upgrade_controller.cpp
    src/core/logic_waveform_data.h
    src/core/logic_waveform_data.cpp
    src/core/logic_transition_model.h
    src/core/logic_transition_model.cpp
    src/core/sbq_daq_protocol.h
    src/core/sbq_adc_client.h
    src/core/sbq_adc_client.cpp

    src/platform/window_chrome.h
    src/platform/window_chrome.cpp

    src/ui/backdrop.h
    src/ui/backdrop.cpp
    src/ui/main_window.h
    src/ui/main_window.cpp
    src/ui/sidebar.h
    src/ui/sidebar.cpp
    src/ui/title_bar.h
    src/ui/title_bar.cpp
    src/ui/splash.h
    src/ui/splash.cpp

    src/ui/widgets/glass_card.h
    src/ui/widgets/glass_card.cpp
    src/ui/widgets/icon_button.h
    src/ui/widgets/icon_button.cpp
    src/ui/widgets/pill_button.h
    src/ui/widgets/pill_button.cpp
    src/ui/widgets/section_header.h
    src/ui/widgets/section_header.cpp
    src/ui/widgets/feature_tile.h
    src/ui/widgets/feature_tile.cpp
    src/ui/widgets/thin_progress_bar.h
    src/ui/widgets/thin_progress_bar.cpp
    src/ui/widgets/logic_waveform_view.h
    src/ui/widgets/logic_waveform_view.cpp
    src/ui/widgets/charge_wave_plot.h
    src/ui/widgets/charge_wave_plot.cpp
    src/ui/widgets/sbq_scope_plot.h
    src/ui/widgets/sbq_scope_plot.cpp
    src/ui/widgets/status_pill.h
    src/ui/widgets/status_pill.cpp
    src/ui/widgets/chevron_combo_box.h
    src/ui/widgets/chevron_combo_box.cpp

    src/pages/home_page.h
    src/pages/home_page.cpp
    src/pages/settings_page.h
    src/pages/settings_page.cpp
    src/pages/charge_protocol_page.h
    src/pages/charge_protocol_page.cpp
    src/pages/device_upgrade_page.h
    src/pages/device_upgrade_page.cpp
    src/pages/logic_timing_page.h
    src/pages/logic_timing_page.cpp
    src/pages/sbq_daq_page.h
    src/pages/sbq_daq_page.cpp

    src/modules/charge_protocol_module.h
    src/modules/charge_protocol_module.cpp
    src/modules/device_upgrade_module.h
    src/modules/device_upgrade_module.cpp
    src/modules/logic_timing_module.h
    src/modules/logic_timing_module.cpp
    src/modules/sbq_daq_module.h
    src/modules/sbq_daq_module.cpp
)

# Windows 可执行文件图标（资源管理器与桌面快捷方式都会用它）
if(WIN32)
    list(APPEND DSTO_SOURCES resources/app.rc)
endif()

qt_add_executable(DaSTo
    WIN32 MACOSX_BUNDLE
    ${DSTO_SOURCES}
)

target_include_directories(DaSTo PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

# 版本号统一由 CMake 注入，代码里用 DSTO_VERSION
target_compile_definitions(DaSTo PRIVATE DSTO_VERSION="${PROJECT_VERSION}")

target_link_libraries(DaSTo
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Svg
        Qt6::Network
        Qt6::SerialPort
        Qt6::Core5Compat
)

if(WIN32)
    # DWM 圆角与深色边框
    target_link_libraries(DaSTo PRIVATE dwmapi shell32)
endif()


if(DSTO_BUILD_TESTS)
    enable_testing()
    find_package(Qt6 6.5 REQUIRED COMPONENTS Test)

    qt_add_executable(tst_logic_waveform_data
        tests/test_logic_waveform_data.cpp
        src/core/logic_waveform_data.h
        src/core/logic_waveform_data.cpp
    )

    target_include_directories(tst_logic_waveform_data PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(tst_logic_waveform_data
        PRIVATE
            Qt6::Core
            Qt6::Gui
            Qt6::Core5Compat
            Qt6::Test
    )

    add_test(NAME logic_waveform_data COMMAND tst_logic_waveform_data)
endif()
install(TARGETS DaSTo
    BUNDLE  DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

qt_generate_deploy_app_script(
    TARGET DaSTo
    OUTPUT_SCRIPT deploy_script
    NO_UNSUPPORTED_PLATFORM_ERROR
)
install(SCRIPT ${deploy_script})
