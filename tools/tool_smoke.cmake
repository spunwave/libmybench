# SPDX-License-Identifier: MPL-2.0
# SPDX-FileCopyrightText: 2026 Martin Dolez
# lmb-tool through the generic API only, with the test plugin: an unknown device, a plugin file
# given on the command line. Nothing is written to disk, so it can run beside the other tests.
execute_process(COMMAND ${TOOL} info --device nope:0 RESULT_VARIABLE rc ERROR_VARIABLE err)
if(rc EQUAL 0 OR NOT err MATCHES "no such device")
    message(FATAL_ERROR "an unknown device must fail with a message: ${rc}\n${err}")
endif()
# Plugins: a file given on the command line is loaded and its device listed.
if(NOT PLUGIN)
    message(FATAL_ERROR "PLUGIN (the test plugin) is not set")
endif()
execute_process(COMMAND ${TOOL} list --no-sim --no-plugins --plugin ${PLUGIN} OUTPUT_VARIABLE out RESULT_VARIABLE rc)
if(NOT rc EQUAL 0 OR NOT out MATCHES "tplug:1\ttplug\tPlugin device")
    message(FATAL_ERROR "plugin device not listed: ${rc}\n${out}")
endif()
execute_process(COMMAND ${TOOL} plugins --no-plugins --plugin ${PLUGIN} OUTPUT_VARIABLE out RESULT_VARIABLE rc)
if(NOT rc EQUAL 0 OR NOT out MATCHES "test-plugin\t1.2.3\tloaded\t1 families")
    message(FATAL_ERROR "plugins failed: ${rc}\n${out}")
endif()
execute_process(COMMAND ${TOOL} problems --no-plugins --plugin ${PLUGIN} OUTPUT_VARIABLE out RESULT_VARIABLE rc)
if(NOT rc EQUAL 0 OR NOT out MATCHES "tplug\tUSB")
    message(FATAL_ERROR "problems failed: ${rc}\n${out}")
endif()
execute_process(COMMAND ${TOOL} sim --device sim:tplug --no-plugins --plugin ${PLUGIN} --set gain=4 --set note=hi --set mode=1
                OUTPUT_VARIABLE out RESULT_VARIABLE rc)
if(NOT rc EQUAL 0 OR NOT out MATCHES "gain\t4 V\tGain" OR NOT out MATCHES "note\thi\t" OR NOT out MATCHES "mode\t1\t")
    message(FATAL_ERROR "sim parameters failed: ${rc}\n${out}")
endif()
execute_process(COMMAND ${TOOL} sim --device sim:tplug --no-plugins --plugin ${PLUGIN} --set gain=99 RESULT_VARIABLE rc ERROR_VARIABLE err)
if(rc EQUAL 0)
    message(FATAL_ERROR "an out-of-range parameter must fail")
endif()
