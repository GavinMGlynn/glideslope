# credentials_judged.cmake - client.cmake's judge of a run's standard error
# calls a line a credential when it carries one, and only then.
#
#   cmake -P credentials_judged.cmake
#
# A ; is written @SEMI@ below, since it would split CMake's list.
#
# Every client test's standard error passes through it, so a line it misjudges
# either fails a good run or lets a key through. Each line below is one the
# client says or could say; the count of them walked is asserted.
cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/client.cmake")

# What the client prints when a request withheld this way fails, and what
# Cesium Native logs of a refusal: both must pass.
set(_passing
    "glideslope: http://127.0.0.1:42783/REST/v1/Imagery/Metadata/Aerial?incl=ImageryProviders&key=(withheld)&uriScheme=https: Timeout was reached"
    "- Received status code 429 for tileset http://127.0.0.1:1/v1/3dtiles/root.json?key=(withheld)"
    "glideslope: http://t.example/root.json?key=(withheld): given up, unfinished"
    "a URL with the key empty: http://t.example/root.json?key=&session=1"
    "escaped: https://x.example/go?to=root.json%3Fkey%3D(withheld)%26session%3Dkept"
    "in HTML: <a href=\"root.json?a=1&amp@SEMI@Key=(withheld)\">"
    "prose: the key=1 and monkey=2 are not parameters"
)
# And every way of carrying one: each must fail.
set(_failing
    "http://t.example/root.json?key=AIzaFAKEkey"
    "http://t.example/root.json?Key=AIzaFAKEkey"
    "http://t.example/root.json?a=1&ACCESS_TOKEN=eyJfake"
    "http://t.example/root.json#token=fake"
    "<a href=\"root.json?a=1&amp@SEMI@key=fake\">"
    "https://x.example/go?to=root.json%3Fkey%3Dfake%26session%3Dkept"
    "https://x.example/go?to=root.json%3Fa%3D1%26api_key%3Dfake"
    "http://t.example/root.json?apikey=fake: Timeout was reached"
    "http://t.example/root.json?password=fake@SEMI@and on"
)

set(_walked 0)
set(_failures "")
foreach(_line IN LISTS _passing)
    string(REPLACE "@SEMI@" ";" _line "${_line}")
    glideslope_credentials_said("${_line}" _why)
    if(NOT _why STREQUAL "")
        string(APPEND _failures "\n  called a credential, and is not: ${_line}")
    endif()
    math(EXPR _walked "${_walked} + 1")
endforeach()
foreach(_line IN LISTS _failing)
    string(REPLACE "@SEMI@" ";" _line "${_line}")
    glideslope_credentials_said("${_line}" _why)
    if(_why STREQUAL "")
        string(APPEND _failures "\n  not called a credential, and is: ${_line}")
    endif()
    math(EXPR _walked "${_walked} + 1")
endforeach()

# The key a run was given, anywhere in what it says.
set(ENV{GLIDESLOPE_GOOGLE_MAPS_KEY} "fake-google-key-for-the-judge")
glideslope_credentials_said("it said fake-google-key-for-the-judge, plainly" _why)
if(_why STREQUAL "")
    string(APPEND _failures "\n  the key the run was given was not seen")
endif()
math(EXPR _walked "${_walked} + 1")

list(LENGTH _passing _p)
list(LENGTH _failing _f)
math(EXPR _expected "${_p} + ${_f} + 1")
if(NOT _walked EQUAL _expected OR NOT _walked EQUAL 17)
    message(FATAL_ERROR "walked ${_walked} lines of ${_expected}, and 17 are written")
endif()
if(NOT _failures STREQUAL "")
    message(FATAL_ERROR "the judge of credentials misjudged:${_failures}")
endif()
message(STATUS "17 lines judged: 7 carrying none, 9 carrying one, and the run's own key")
