# committed_assets.cmake - what is committed under assets/ is what the script
# that makes it makes: tools/make_c172p.py from the pinned JSBSim,
# tools/make_mosquito_propeller.py and tools/make_mosquito_fb6.py,
# tools/make_models.py from the pinned FlightGear files, or
# tools/align_models.py from those models and the flight models they draw.
#
#   cmake -DROOT=<source dir> -DPYTHON=<python3, or empty> -DSCRIPT=<tools/...py>
#         [-DARGS=<arg;arg>] -P committed_assets.cmake
#
# Needs Python 3. Without it the test reports itself skipped (exit 77), never
# passed, and a script that exits 77 itself - because what it reads has not
# been fetched - is skipped the same way.
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")

if(NOT PYTHON)
    message(STATUS "no Python 3 found; cannot run ${SCRIPT} --check")
    cmake_language(EXIT 77)
endif()
glideslope_execute_process(COMMAND "${PYTHON}" "${ROOT}/${SCRIPT}" --check ${ARGS}
                RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
if(_rc EQUAL 77)
    message(STATUS "${_out}${_err}")
    cmake_language(EXIT 77)
endif()
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "${PYTHON} ${SCRIPT} exited ${_rc}\n${_out}${_err}")
endif()
