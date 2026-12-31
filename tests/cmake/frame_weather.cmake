# frame_weather.cmake - weather you can see: cloud where a report puts it,
# haze that hides what is beyond its visibility, and rain.
#
#   cmake -DPROGRAM=<glideslope> -DCLI=<glideslope_cli>
#         -DSKY=<glideslope_sky_check> -DTERRAIN=<glideslope_terrain_check>
#         -DDRIVER=<driver> -DWORK=<dir> -DCACHE=<downloads dir> -DDATA=<data dir>
#         [-DPART=drift|side|shaft|cumulonimbus|blend|falling] -P frame_weather.cmake
#
# **Cloud.** A report of broken cloud at 1,500 ft, observed at Hawera on the
# Taranaki plain. `glideslope_cli sky` gives the deck's base from the DEM's
# ground there, and the nearest places where the deck is thick cloud and
# where it has a gap. Over thick cloud, from 30 m below the base, the frame
# looking straight up is cloud and looking down is the ground; from 30 m above
# the base, looking level, it is a whiteout. In the gap, from 30 m above the
# base, looking up, the middle tenth of the frame - straight up - is clear
# sky. So the base is drawn within 30 m - 100 ft - of where the report puts
# it, and broken: cloud and gaps where the deck has them. (Every shot looking
# up for clear sky judges its middle: towards its corners nearest the sun, 45
# degrees up, the sky behind the haze is the sun's scattered light, white.)
#
# **Visibility.** A report of 3,000 m in mist, observed on Taranaki's eastern
# slope, seen from 465 m above the slope looking down it: glideslope_terrain_
# check holds the frame to the DEM ray-cast faded by Koschmieder's law, the
# ground beyond 3,000 m hidden and the ground within 1,000 m seen. The haze it
# fades into is lit by the terrain's sun, north-west and 45 degrees up
# (gfx::haze_light): down the slope, south-east, away from the sun, it is
# dimmer than its colour over all the ground beyond 3,000 m; up it, towards
# the sun, brighter than its colour there at the most, and everywhere
# brighter than away from it. Under overcast at 5,000 ft the sun's light does
# not reach it: down the slope again it is the cloud base's grey, lit the
# same from every side, as the reference is with sunlit=0. Each frame held
# to the unlit haze - or under overcast to the open air's - fails, so the
# shots tell them apart. In the open air the sky above the skyline is held to
# the background gfx::Sky makes, lit along each pixel's direction as the haze
# is (gfx::background_through): within 8 at the 99th percentile, and not so
# held to it unlit.
#
# **Rain.** The same report in heavy rain, and dry: streaks, lighter than what
# is behind them.
#
# **Drift** (`-DPART=drift`, this alone). The broken deck in its METAR's
# wind, 270 at 12 kt: 6.173 m/s towards the east. `glideslope_cli sky ... 600`
# names a place the cloud has come to in 600 s - thick for 250 m all round
# then, clear at 0 - and one it has left. Shot at tick 72,000, 600 s on, and
# at the start: where it arrived, looking up from below the base it is cloud
# at 600 s and from inside the deck's height it is clear sky at 0; where it
# left, clear sky at 600 s and cloud at 0. So the deck has moved 3,704 m
# downwind, within the 250 m the places are thick or clear for all round.
# And again 3,000 s on, 18.5 km downwind: past the 12 km at which the deck's
# texture is made again (gfx/sky.hpp), so both its moving and its making
# again are drawn. And in 360 at 12 kt, 600 s on, 3,704 m south: the
# texture's other axis.
#
# **Side** (`-DPART=side`, this alone). The broken deck is 300 m deep.
# `glideslope_cli sky` names a gap from which, in one of 16 directions,
# thick cloud begins 400 to 900 m off with clear air before it. From there
# at the deck's middle height, looking level into that cloud, the middle
# tenth of the frame is cloud: its side, where between two sheets the line
# of sight would run on to the distance. Looking up from the same place at
# its top's height halfway to the cloud, past where its top is, the middle
# tenth is sky: the side stands no higher than the deck's top. Both again
# 3,000 s on, from the gap `sky ... 3000` names: the sides carried 18.5 km
# downwind and made again on the way, as the sheets' texture is. And at each
# shot the client says the cloud's density at the middle of every side within
# 20 km, from where each is drawn: 5th to 95th percentile within 0.3 to 0.7,
# the median within 0.45 to 0.55, so the sides stand at the cloud's edge.
# And rounded: `sky` says, from the same place at the deck's middle height
# looking level, the highest line of sight meeting the rounded cloud
# (world::in_rounded_cloud, sampled from the pattern) and the one were its
# sides upright, at least 2 degrees apart. Shot so with the cloud and again
# with none, the cloud's top is seen against the sky within 1 degree of the
# rounded line, in the median column of the middle tenth.
# **Rain shafts** (`-DPART=shaft`, this alone): from the side's gap 100 m below the base,
# looking down at the ground 250 m past the cloud's edge, the shaft under
# the cloud lies over it. The same report in light, moderate and heavy rain,
# in drizzle and in snow, is held to it dry (glideslope_sky_check shaft): the
# middle tenth of the frame is the shaft's alpha of the way from the dry
# frame's colour to the cloud base's - 0.259, 0.563 and 0.808, the
# extinction 0.3 R^0.63 per km through 1,000 m at 1, 5 and 15 mm/h (gfx/
# sky.hpp) - within 0.05; in drizzle and snow, none. And heavy rain again
# 3,000 s on: the shafts carried with the sides.
#
# **What falls, out to where it can be seen** (`-DPART=falling`, this alone).
# Under overcast at 1,500 ft, from 300 m looking across the plain, in light,
# moderate and heavy rain, drizzle and snow, and with nothing falling. The
# client says how far a streak or flake can be seen (gfx::falling_reach_m):
# within 2 mm of the figure worked out here from each one's look, 320x240 at
# 60 degrees and 6,000 m of visibility. It says how far it drew them: the
# farthest within the last tenth of that, and none past it. In rain the frame
# shows streaks one or two pixels long - a 0.6 m streak is that short beyond
# 50 m, or where the ground or another streak cuts it short - at least 20, 40
# and 80 of them by intensity: drawn only within the 40 m box about the eye,
# 7, 12 and 25 were.
#
# **Cumulonimbus** (`-DPART=cumulonimbus`, this alone). A few cumulonimbus
# at 3,000 ft, its tower 0.188 of the sky to the anvil's base at 8,300 m
# above sea level, and its anvil 0.340 of it from there to 11,000 m, of the
# tower's pattern: over all of the tower and past it. `glideslope_cli sky`
# names a place where the tower is clear for 500 m all round and the anvil
# thick, and one where both are clear. From 6,800 m above sea level at each,
# looking up, the middle tenth of the frame is cloud - the anvil's underside,
# overhanging where there is no tower - and then sky.
#
# **Blend** (`-DPART=blend`, this alone). A clear sky's report, and one of
# overcast at 1,500 ft blended in over the flight's five minutes from 10 s
# (`--metar-then`), as a flight's next report is (world::ReportedWeather).
# Looking up from 30 m below the overcast's base, at the station: at the
# start the frame is sky, the clear report's alone; at 311 s, past the blend,
# cloud, the overcast's alone. 75, 150 and 225 s into the blend the client says it drew two
# reports' skies at shares 0.25, 0.5 and 0.75 - the blend's fraction gone, as
# the air is - and each frame is between the two, further on the way to the
# overcast at each: the sky blends, it does not step.
#
# The DEM's tiles and the geoid come from CACHE: without the network the test
# is skipped (exit 77) unless GLIDESLOPE_REQUIRE_NETWORK is set.

cmake_minimum_required(VERSION 3.28)
include("${CMAKE_CURRENT_LIST_DIR}/leash.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/client.cmake")

set(_station_lat -39.553)
set(_station_lon 174.267)
set(_broken "METAR NZHA 180800Z 27012KT 9999 BKN015 14/10 Q1016")
set(_rain "METAR NZHA 180800Z 27012KT 6000 +RA BKN015 14/10 Q1016")
set(_dry "METAR NZHA 180800Z 27012KT 6000 BKN015 14/10 Q1016")
set(_mist "METAR NZNP 180800Z 27008KT 3000 BR NSC 12/11 Q1015")
set(_mist_overcast "METAR NZNP 180800Z 27008KT 3000 BR OVC050 12/11 Q1015")
set(_northerly "METAR NZHA 180800Z 36012KT 9999 BKN015 14/10 Q1016")
set(_storm "METAR NZHA 180800Z 27012KT 9999 FEW030CB 14/10 Q1016")
set(_cloudless "METAR NZHA 180800Z 27012KT 9999 SKC 14/10 Q1016")
set(_overcast "METAR NZHA 180830Z 27012KT 9999 OVC015 14/10 Q1016")

file(MAKE_DIRECTORY "${WORK}")
set(ENV{GLIDESLOPE_CACHE} "${CACHE}")
set(ENV{LSAN_OPTIONS} "exitcode=0")

# "581.518", with three decimals, as whole millimetres; and back.
function(millimetres text out)
    if(NOT text MATCHES "^(-?)([0-9]+)\\.([0-9][0-9][0-9])$")
        message(FATAL_ERROR "not a height to the millimetre: ${text}")
    endif()
    set(_sign "${CMAKE_MATCH_1}")
    set(_whole "${CMAKE_MATCH_2}")
    set(_part "${CMAKE_MATCH_3}")
    string(REGEX REPLACE "^0+([0-9])" "\\1" _whole "${_whole}")
    string(REGEX REPLACE "^0+([0-9])" "\\1" _part "${_part}")
    math(EXPR _v "${_sign}(${_whole} * 1000 + ${_part})")
    set(${out} ${_v} PARENT_SCOPE)
endfunction()
function(metres value out)
    set(_sign "")
    if(value LESS 0)
        set(_sign "-")
        math(EXPR value "-(${value})")
    endif()
    math(EXPR _whole "${value} / 1000")
    math(EXPR _part "${value} % 1000")
    string(LENGTH "${_part}" _digits)
    while(_digits LESS 3)
        set(_part "0${_part}")
        string(LENGTH "${_part}" _digits)
    endwhile()
    set(${out} "${_sign}${_whole}.${_part}" PARENT_SCOPE)
endfunction()

# Where the broken deck should be: 1,500 ft - 457.2 m - above the station's
# ground, which the DEM gives.
glideslope_execute_process(COMMAND "${CLI}" height ${_station_lat} ${_station_lon}
                RESULT_VARIABLE _rc OUTPUT_VARIABLE _height ERROR_VARIABLE _err)
glideslope_skip_when_not_downloaded(${_rc} "${_err}")
if(NOT _rc EQUAL 0 OR NOT _height MATCHES "above the WGS84 ellipsoid +([0-9]+\\.[0-9][0-9][0-9]) m")
    message(FATAL_ERROR "glideslope_cli height exited ${_rc}\n${_height}${_err}")
endif()
millimetres("${CMAKE_MATCH_1}" _ground)
math(EXPR _base "${_ground} + 457200")
metres(${_base} _base_text)

# Where it is thick and where it has gaps.
glideslope_execute_process(COMMAND "${CLI}" sky "${_broken}" ${_station_lat} ${_station_lon}
                RESULT_VARIABLE _rc OUTPUT_VARIABLE _sky ERROR_VARIABLE _err)
glideslope_skip_when_not_downloaded(${_rc} "${_err}")
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "glideslope_cli sky exited ${_rc}\n${_err}")
endif()
message(STATUS "${_sky}")
if(NOT _sky MATCHES "deck 1 cover 0\\.750 base ([0-9.]+) [^\n]*base ([0-9.]+) m above the ellipsoid")
    message(FATAL_ERROR "no broken deck in:\n${_sky}")
endif()
if(NOT CMAKE_MATCH_2 STREQUAL _base_text)
    message(FATAL_ERROR "the deck's base is ${CMAKE_MATCH_2} m above the ellipsoid, not "
                        "1,500 ft above the ground there, ${_base_text} m")
endif()
if(NOT _sky MATCHES "cloudy at (-?[0-9.]+,-?[0-9.]+)")
    message(FATAL_ERROR "no thick cloud near the station:\n${_sky}")
endif()
set(_cloudy "${CMAKE_MATCH_1}")
if(NOT _sky MATCHES "clear at (-?[0-9.]+,-?[0-9.]+)")
    message(FATAL_ERROR "no gap near the station:\n${_sky}")
endif()
set(_clear "${CMAKE_MATCH_1}")
math(EXPR _below_mm "${_base} - 30000")
math(EXPR _inside_mm "${_base} + 30000")
math(EXPR _below_up_mm "${_below_mm} + 1000000")
math(EXPR _inside_up_mm "${_inside_mm} + 1000000")
metres(${_below_mm} _below)
metres(${_inside_mm} _inside)
metres(${_below_up_mm} _below_up)
metres(${_inside_up_mm} _inside_up)

# Shoots the terrain screen, tinted, in a report's weather.
function(shoot name at toward report)
    set(_shot "${WORK}/weather-${name}-${DRIVER}.bmp")
    file(REMOVE "${_shot}")
    glideslope_execute_process(COMMAND "${PROGRAM}" --headless --gpu-driver "${DRIVER}" --size 320x240
                            --screen terrain --at "${at}" --toward "${toward}"
                            --imagery off --metar "${report}" ${ARGN}
                            --shot "${_shot}"
                    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
    glideslope_skip_when_not_downloaded(${_rc} "${_err}")
    if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "glideslope exited ${_rc}\n${_err}")
    endif()
    glideslope_judge_leaks("${_err}")
    set(_said_${name} "${_out}" PARENT_SCOPE)
endfunction()

# Holds a shot to what it should show.
function(judge name)
    glideslope_execute_process(COMMAND "${SKY}" "${WORK}/weather-${name}-${DRIVER}.bmp" ${ARGN}
                    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
    message(STATUS "${name}: ${_out}")
    if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "${name}: ${_out}${_err}")
    endif()
endfunction()

set(_at_station --station "${_station_lat},${_station_lon}")
if(PART STREQUAL "falling")
  # Under overcast, from 300 m looking across the plain, each of what falls
  # and nothing: what the client drew, and the frame.
  set(_low "${_station_lat},${_station_lon},300")
  set(_across "-39.54,174.24,500")
  set(_overcast_dry "METAR NZHA 180800Z 27012KT 6000 OVC015 14/10 Q1016")
  shoot(falling-dry "${_low}" "${_across}" "${_overcast_dry}" ${_at_station})
  # Each: its name, what the report says, the reach worked out from the look
  # (gfx::falling_look) apart from the program - 320x240 at 60 degrees, a
  # focal length of 207.846 pixels, 6,000 m of visibility - in millimetres,
  # and the short streaks the frame must show (rain alone: drizzle's streaks
  # and snow's flakes are short near the eye too).
  # The short streaks' least: drawn out to the reach 55, 116 and 243 were
  # seen; drawn only within the 40 m box, 7, 12 and 25.
  foreach(_fall "light:-RA :222876:20" "moderate:RA :222876:40"
                "heavy:+RA :263687:80" "drizzle:DZ :131642:" "snow:SN :81627:")
      string(REPLACE ":" ";" _fall "${_fall}")
      list(GET _fall 0 _name)
      list(GET _fall 1 _what)
      list(GET _fall 2 _reach_want)
      list(LENGTH _fall _n)
      set(_least "")
      if(_n GREATER 3)
          list(GET _fall 3 _least)
      endif()
      string(REPLACE "6000 " "6000 ${_what}" _report "${_overcast_dry}")
      shoot(falling-${_name} "${_low}" "${_across}" "${_report}" ${_at_station})
      if(NOT _said_falling-${_name} MATCHES
             "([0-9]+) of what falls drawn, ([0-9]+) of them beyond 20 m, the farthest at ([0-9.]+) m, seen to ([0-9.]+) m")
          message(FATAL_ERROR "${_name}: the client did not say what falls was drawn:\n"
                              "${_said_falling-${_name}}")
      endif()
      set(_beyond "${CMAKE_MATCH_2}")
      millimetres("${CMAKE_MATCH_3}" _farthest)
      millimetres("${CMAKE_MATCH_4}" _reach)
      message(STATUS "${_name}: ${CMAKE_MATCH_1} drawn, ${_beyond} beyond 20 m, the farthest "
                     "at ${CMAKE_MATCH_3} m, seen to ${CMAKE_MATCH_4} m")
      math(EXPR _off "${_reach} - ${_reach_want}")
      if(_off GREATER 2 OR _off LESS -2)
          message(FATAL_ERROR "${_name}: seen to ${_reach} mm, not the ${_reach_want} its "
                              "look gives (within 2)")
      endif()
      # Drawn out to it, and no farther: the farthest within its last tenth.
      math(EXPR _tenth "${_reach} * 9 / 10")
      if(_farthest GREATER _reach OR _farthest LESS _tenth OR _beyond EQUAL 0)
          message(FATAL_ERROR "${_name}: drawn out to ${_farthest} mm, not within the last "
                              "tenth of the ${_reach} it is seen to")
      endif()
      if(NOT _least STREQUAL "")
          judge(falling-${_name} streaks "${WORK}/weather-falling-dry-${DRIVER}.bmp" ${_least})
      endif()
  endforeach()
  return()
endif()
if(PART STREQUAL "blend")
  set(_eye "${_station_lat},${_station_lon},${_below}")
  set(_up "${_station_lat},${_station_lon},${_below_up}")
  set(_then --metar-then "${_overcast}" --metar-then-at 10)
  shoot(blend-0 "${_eye}" "${_up}" "${_cloudless}" ${_at_station} ${_then})
  shoot(blend-301 "${_eye}" "${_up}" "${_cloudless}" ${_at_station} ${_then} --shot-at 37320)
  if(NOT _said_blend-0 MATCHES "the sky of 1 reports at [0-9.]+ s: 1\\.000000\n")
      message(FATAL_ERROR "at 0 s, not the clear report's sky alone:\n${_said_blend-0}")
  endif()
  if(NOT _said_blend-301 MATCHES "the sky of 1 reports at 311\\.000 s: 1\\.000000\n")
      message(FATAL_ERROR "at 301 s, not the overcast's sky alone:\n${_said_blend-301}")
  endif()
  judge(blend-0 sky centre)
  judge(blend-301 cloud)
  set(_before -1)
  foreach(_at 75 150 225)
      math(EXPR _tick "(${_at} + 10) * 120")
      math(EXPR _t "${_at} + 10")
      shoot(blend-${_at} "${_eye}" "${_up}" "${_cloudless}" ${_at_station} ${_then}
            --shot-at ${_tick})
      # The overcast's share the blend's fraction gone, the clear's the rest,
      # the fainter first.
      if(_at EQUAL 75)
          set(_shares "0\\.250000 0\\.750000")
      elseif(_at EQUAL 150)
          set(_shares "0\\.500000 0\\.500000")
      else()
          set(_shares "0\\.250000 0\\.750000")
      endif()
      if(NOT _said_blend-${_at} MATCHES "the sky of 2 reports at ${_t}\\.000 s: ${_shares}\n")
          message(FATAL_ERROR "at ${_at} s, not the two reports' skies at their shares:\n"
                              "${_said_blend-${_at}}")
      endif()
      glideslope_execute_process(COMMAND "${SKY}" "${WORK}/weather-blend-${_at}-${DRIVER}.bmp" between
                                         "${WORK}/weather-blend-0-${DRIVER}.bmp"
                                         "${WORK}/weather-blend-301-${DRIVER}.bmp"
                      RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
      message(STATUS "blend-${_at}: ${_out}")
      if(NOT _rc EQUAL 0 OR NOT _out MATCHES "between: ([0-9]+)\\.([0-9][0-9][0-9]) of the way")
          message(FATAL_ERROR "at ${_at} s: ${_out}${_err}")
      endif()
      math(EXPR _along "${CMAKE_MATCH_1} * 1000 + 1${CMAKE_MATCH_2} - 1000")
      if(NOT _along GREATER _before)
          message(FATAL_ERROR "at ${_at} s the frame is ${_along} thousandths of the way to "
                              "the overcast, no further than ${_before} before")
      endif()
      set(_before ${_along})
  endforeach()
  return()
endif()
if(PART STREQUAL "cumulonimbus")
  # A few cumulonimbus at 3,000 ft: its tower from there to the anvil's base,
  # 8,300 m above sea level, and its anvil from there to the tropopause's
  # 11,000 m. From 1,500 m under the anvil's base, where the tower is clear for
  # 500 m all round and the anvil thick, looking up is cloud; where both are
  # clear, it is sky.
  glideslope_execute_process(COMMAND "${CLI}" sky "${_storm}" ${_station_lat} ${_station_lon}
                  RESULT_VARIABLE _rc OUTPUT_VARIABLE _said ERROR_VARIABLE _err)
  if(NOT _rc EQUAL 0)
      message(FATAL_ERROR "glideslope_cli sky exited ${_rc}\n${_err}")
  endif()
  message(STATUS "${_said}")
  if(NOT _said MATCHES "deck 1 cover 0\\.188 base ([0-9.]+) top 8300\\.000 m above sea level; base ([0-9.]+) m above the ellipsoid")
      message(FATAL_ERROR "the tower is not a few eighths to 8,300 m:\n${_said}")
  endif()
  millimetres("${CMAKE_MATCH_1}" _sea)
  millimetres("${CMAKE_MATCH_2}" _ellipsoid)
  if(NOT _said MATCHES "deck 2 cover 0\\.340 base 8300\\.000 top 11000\\.000 m above sea level" OR
     NOT _said MATCHES "deck 1 is the cumulonimbus's tower, deck 2 its anvil")
      message(FATAL_ERROR "no anvil from 8,300 to 11,000 m over 0.340 of the sky:\n${_said}")
  endif()
  if(NOT _said MATCHES "under the anvil at (-?[0-9.]+,-?[0-9.]+)")
      message(FATAL_ERROR "no place under the anvil clear of its tower:\n${_said}")
  endif()
  set(_under "${CMAKE_MATCH_1}")
  if(NOT _said MATCHES "clear of the storm at (-?[0-9.]+,-?[0-9.]+)")
      message(FATAL_ERROR "no place clear of the storm:\n${_said}")
  endif()
  set(_outside "${CMAKE_MATCH_1}")
  # 6,800 m above sea level, above the ellipsoid.
  math(EXPR _eye_mm "6800000 + ${_ellipsoid} - ${_sea}")
  math(EXPR _up_mm "${_eye_mm} + 1000000")
  metres(${_eye_mm} _eye)
  metres(${_up_mm} _up)
  shoot(anvil "${_under},${_eye}" "${_under},${_up}" "${_storm}" ${_at_station})
  judge(anvil cloud centre)
  shoot(no-anvil "${_outside},${_eye}" "${_outside},${_up}" "${_storm}" ${_at_station})
  judge(no-anvil sky centre)
  return()
endif()
if(PART STREQUAL "side" OR PART STREQUAL "shaft")
  # Level, from a gap at the deck's middle height, at a cloud 400 to 900 m off:
  # its side, where between the sheets alone the line of sight would pass
  # through to the distance. And up past where its top is, from the same
  # place: the sky, so the side stands no higher than the deck.
  if(NOT _sky MATCHES "base ([0-9.]+) top ([0-9.]+) m above sea level")
      message(FATAL_ERROR "no deck's top in:\n${_sky}")
  endif()
  millimetres("${CMAKE_MATCH_1}" _sea_base)
  millimetres("${CMAKE_MATCH_2}" _sea_top)
  math(EXPR _depth "${_sea_top} - ${_sea_base}")
  if(NOT _depth EQUAL 300000)
      message(FATAL_ERROR "the broken deck is ${_depth} mm deep, not 300 m")
  endif()
  math(EXPR _middle_mm "${_base} + ${_depth} / 2")
  math(EXPR _top_mm "${_base} + ${_depth}")
  metres(${_middle_mm} _middle)
  metres(${_top_mm} _top)
  # At the start, and 3,000 s on: carried 18.5 km east, past the 12 km at
  # which the sides are made again, so their moving and remaking are shot.
  foreach(_seconds 0 3000)
      set(_said "${_sky}")
      set(_later "")
      if(_seconds GREATER 0)
          glideslope_execute_process(COMMAND "${CLI}" sky "${_broken}" ${_station_lat}
                                             ${_station_lon} ${_seconds}
                          RESULT_VARIABLE _rc OUTPUT_VARIABLE _said ERROR_VARIABLE _err)
          if(NOT _rc EQUAL 0)
              message(FATAL_ERROR "glideslope_cli sky ${_seconds} exited ${_rc}\n${_err}")
          endif()
          math(EXPR _tick "${_seconds} * 120")
          set(_later --shot-at ${_tick})
      endif()
      if(NOT _said MATCHES "beside at (-?[0-9.]+,-?[0-9.]+) toward (-?[0-9.]+,-?[0-9.]+) past (-?[0-9.]+,-?[0-9.]+); cloud from ([0-9]+) m")
          message(FATAL_ERROR "no gap beside a cloud ${_seconds} s on:\n${_said}")
      endif()
      set(_beside "${CMAKE_MATCH_1}")
      set(_into "${CMAKE_MATCH_2}")
      set(_past "${CMAKE_MATCH_3}")
      message(STATUS "${_seconds} s on, beside at ${_beside}, cloud from ${CMAKE_MATCH_4} m")
      if(PART STREQUAL "side")
          shoot(side-${_seconds} "${_beside},${_middle}" "${_into},${_middle}" "${_broken}"
                ${_at_station} ${_later})
          judge(side-${_seconds} cloud centre)
          # Where the sides stand: at the cloud's edge, as the sheets draw it.
          if(NOT _said_side-${_seconds} MATCHES "([0-9]+) of the cloud's sides within 20 km, the cloud's density at their middles ([01])\\.([0-9][0-9][0-9]) to ([01])\\.([0-9][0-9][0-9]) \\(5th to 95th percentile\\), median ([01])\\.([0-9][0-9][0-9])")
              message(FATAL_ERROR "${_seconds} s on, the shot did not say where the cloud's "
                                  "sides stand:\n${_said_side-${_seconds}}")
          endif()
          set(_sides ${CMAKE_MATCH_1})
          math(EXPR _low "${CMAKE_MATCH_2} * 1000 + 1${CMAKE_MATCH_3} - 1000")
          math(EXPR _high "${CMAKE_MATCH_4} * 1000 + 1${CMAKE_MATCH_5} - 1000")
          math(EXPR _median "${CMAKE_MATCH_6} * 1000 + 1${CMAKE_MATCH_7} - 1000")
          message(STATUS "${_seconds} s on, ${_sides} sides within 20 km: the cloud's density at "
                         "their middles ${_low} to ${_high} thousandths, median ${_median}")
          if(_sides LESS 100 OR _low LESS 300 OR _high GREATER 700 OR _median LESS 450 OR
             _median GREATER 550)
              message(FATAL_ERROR "${_seconds} s on, the cloud's sides are not at its edge: "
                                  "${_sides} within 20 km (100 at least), its density at their "
                                  "middles ${_low} to ${_high} thousandths (within 300 to 700), "
                                  "median ${_median} (within 450 to 550)")
          endif()
          shoot(over-side-${_seconds} "${_beside},${_middle}" "${_past},${_top}" "${_broken}"
                ${_at_station} ${_later})
          judge(over-side-${_seconds} sky centre)
          # Rounded: from the same place level, the cloud's top seen against
          # the sky where its shape puts it, and not where upright sides would.
          if(NOT _said MATCHES "its silhouette from there level at [0-9.]+ m: ([0-9.]+) degrees up, ([0-9.]+) were its sides upright")
              message(FATAL_ERROR "${_seconds} s on, no silhouette said:\n${_said}")
          endif()
          set(_rounded_up ${CMAKE_MATCH_1})
          set(_upright_up ${CMAKE_MATCH_2})
          message(STATUS "${_seconds} s on, the silhouette ${_rounded_up} degrees up, "
                         "${_upright_up} were the sides upright")
          # Hundredths of a degree apart: twice the 1.0 allowed at least.
          string(REPLACE "." "" _rounded_centi "${_rounded_up}")
          string(REPLACE "." "" _upright_centi "${_upright_up}")
          math(EXPR _apart "${_upright_centi} - ${_rounded_centi}")
          if(_apart LESS 200)
              message(FATAL_ERROR "${_seconds} s on, the view is not a test of the cloud's "
                                  "shape: ${_rounded_up} degrees rounded, ${_upright_up} "
                                  "upright (2.00 apart at least)")
          endif()
          string(REPLACE "BKN015" "NSC" _cloudless_here "${_broken}")
          shoot(silhouette-${_seconds} "${_beside},${_middle}" "${_into},${_middle}" "${_broken}"
                ${_at_station} ${_later})
          shoot(silhouette-clear-${_seconds} "${_beside},${_middle}" "${_into},${_middle}"
                "${_cloudless_here}" ${_at_station} ${_later})
          judge(silhouette-${_seconds} silhouette
                "${WORK}/weather-silhouette-clear-${_seconds}-${DRIVER}.bmp" ${_rounded_up})
          continue()
      endif()
      # Rain shafts: from 100 m below the base, down at the ground 250 m past
      # the cloud's edge, through the shaft under it. Each report the same
      # but for what falls, held to the dry: in rain the shaft's alpha,
      # 1 - exp(-0.3 R^0.63) at R of 1, 5 and 15 mm/h; drizzle and snow none.
      math(EXPR _shaft_eye_mm "${_base} - 100000")
      metres(${_shaft_eye_mm} _shaft_eye)
      metres(${_ground} _ground_text)
      if(_seconds EQUAL 0)
          set(_falls "light:-RA :0.259" "moderate:RA :0.563" "heavy:+RA :0.808"
                     "drizzle:DZ :0" "snow:SN :0")
      else()
          set(_falls "heavy:+RA :0.808")
      endif()
      shoot(shaft-dry-${_seconds} "${_beside},${_shaft_eye}" "${_into},${_ground_text}"
            "${_broken}" ${_at_station} ${_later})
      foreach(_fall IN LISTS _falls)
          string(REPLACE ":" ";" _fall "${_fall}")
          list(GET _fall 0 _name)
          list(GET _fall 1 _what)
          list(GET _fall 2 _alpha)
          string(REPLACE "9999 " "9999 ${_what}" _report "${_broken}")
          shoot(shaft-${_name}-${_seconds} "${_beside},${_shaft_eye}" "${_into},${_ground_text}"
                "${_report}" ${_at_station} ${_later})
          judge(shaft-${_name}-${_seconds} shaft "${WORK}/weather-shaft-dry-${_seconds}-${DRIVER}.bmp"
                ${_alpha})
      endforeach()
  endforeach()
  return()
endif()
if(PART STREQUAL "drift")
  # Each case: its name, its report, its seconds, and the drift it gives.
  foreach(_case "west-600|${_broken}|600|-?6\\.173 m/s east, -?0\\.000 m/s north"
                "west-3000|${_broken}|3000|-?6\\.173 m/s east, -?0\\.000 m/s north"
                "north-600|${_northerly}|600|-?0\\.000 m/s east, -6\\.173 m/s north")
    string(REPLACE "|" ";" _case "${_case}")
    list(GET _case 0 _name)
    list(GET _case 1 _report)
    list(GET _case 2 _seconds)
    list(GET _case 3 _drifts)
    glideslope_execute_process(COMMAND "${CLI}" sky "${_report}" ${_station_lat} ${_station_lon} ${_seconds}
                    RESULT_VARIABLE _rc OUTPUT_VARIABLE _drift ERROR_VARIABLE _err)
    if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "glideslope_cli sky ${_seconds} exited ${_rc}\n${_err}")
    endif()
    message(STATUS "${_drift}")
    if(NOT _drift MATCHES "deck 1 drifts ${_drifts}; ${_seconds} s on")
        message(FATAL_ERROR "${_name}: the deck does not drift with its wind:\n${_drift}")
    endif()
    if(NOT _drift MATCHES "arrived at (-?[0-9.]+,-?[0-9.]+)")
        message(FATAL_ERROR "nowhere the cloud arrived:\n${_drift}")
    endif()
    set(_arrived "${CMAKE_MATCH_1}")
    if(NOT _drift MATCHES "left at (-?[0-9.]+,-?[0-9.]+)")
        message(FATAL_ERROR "nowhere the cloud left:\n${_drift}")
    endif()
    set(_left "${CMAKE_MATCH_1}")
    math(EXPR _tick "${_seconds} * 120")
    set(_later --shot-at ${_tick})
    shoot(arrived-${_name} "${_arrived},${_below}" "${_arrived},${_below_up}" "${_report}"
          ${_at_station} ${_later})
    judge(arrived-${_name} cloud)
    shoot(arrived-${_name}-first "${_arrived},${_inside}" "${_arrived},${_inside_up}"
          "${_report}" ${_at_station})
    judge(arrived-${_name}-first sky centre)
    shoot(left-${_name} "${_left},${_inside}" "${_left},${_inside_up}" "${_report}"
          ${_at_station} ${_later})
    judge(left-${_name} sky centre)
    shoot(left-${_name}-first "${_left},${_below}" "${_left},${_below_up}" "${_report}"
          ${_at_station})
    judge(left-${_name}-first cloud)
  endforeach()
  return()
endif()
shoot(below-up "${_cloudy},${_below}" "${_cloudy},${_below_up}" "${_broken}" ${_at_station})
judge(below-up cloud)
shoot(below-down "${_cloudy},${_below}" "-39.56,174.28,300" "${_broken}" ${_at_station})
judge(below-down ground)
# Level, toward the gap: inside cloud nothing is seen whichever way one looks,
# where between the deck's sheets one would see its base below and its top
# above.
shoot(inside "${_cloudy},${_inside}" "${_clear},${_inside}" "${_broken}" ${_at_station})
judge(inside whiteout)
shoot(gap "${_clear},${_inside}" "${_clear},${_inside_up}" "${_broken}" ${_at_station})
judge(gap sky centre)

# Visibility, and the haze lit.
set(_eye "-39.33,174.155,1100")
set(_down_the_slope "-39.33636,174.16321,634")
set(_up_the_slope "-39.3084,174.1271,226")
# Holds a shot through the mist to the DEM faded into the lit haze; says how
# lit the haze over the ground beyond the visibility is, as LEAST and MOST,
# in thousandths of its colour.
function(hazy name toward option)
    glideslope_execute_process(COMMAND "${TERRAIN}" "${WORK}/weather-${name}-${DRIVER}.bmp"
                            "${WORK}/weather-${name}-${DRIVER}-reference.bmp"
                            "${WORK}/weather-${name}-${DRIVER}-difference.bmp" "${_eye}"
                            "${toward}" "${CACHE}" "${DATA}" ${option}
                    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
    message(STATUS "${name}: ${_out}")
    if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "${name}: ${_out}${_err}")
    endif()
    if(NOT _out MATCHES "the haze there lit ([01])\\.([0-9][0-9][0-9]) to ([01])\\.([0-9][0-9][0-9]) times")
        message(FATAL_ERROR "${name}: the haze's light not said:\n${_out}")
    endif()
    math(EXPR _least "${CMAKE_MATCH_1} * 1000 + 1${CMAKE_MATCH_2} - 1000")
    math(EXPR _most "${CMAKE_MATCH_3} * 1000 + 1${CMAKE_MATCH_4} - 1000")
    set(_least_${name} ${_least} PARENT_SCOPE)
    set(_most_${name} ${_most} PARENT_SCOPE)
endfunction()
# Down the slope, south-east: away from the sun.
shoot(mist "${_eye}" "${_down_the_slope}" "${_mist}")
hazy(mist "${_down_the_slope}" visibility=3000)
if(NOT _most_mist LESS 1000)
    message(FATAL_ERROR "mist: looking away from the sun, the haze is not dimmer than "
                        "its colour: ${_least_mist} to ${_most_mist} thousandths")
endif()
# Up it, north-west: towards the sun.
shoot(mist-sunward "${_eye}" "${_up_the_slope}" "${_mist}")
hazy(mist-sunward "${_up_the_slope}" visibility=3000)
if(NOT _most_mist-sunward GREATER 1000 OR NOT _least_mist-sunward GREATER _most_mist)
    message(FATAL_ERROR "mist-sunward: looking towards the sun, the haze is not brighter "
                        "than its colour, and everywhere than away from it: "
                        "${_least_mist-sunward} to ${_most_mist-sunward} thousandths, "
                        "away ${_least_mist} to ${_most_mist}")
endif()
# Down it again under overcast, the sun's light shut out: the cloud base's
# grey, the same from every side.
shoot(mist-overcast "${_eye}" "${_down_the_slope}" "${_mist_overcast}")
hazy(mist-overcast "${_down_the_slope}" "visibility=3000,sunlit=0")

# Rain.
set(_low "${_station_lat},${_station_lon},300")
set(_across "-39.54,174.24,500")
shoot(rain "${_low}" "${_across}" "${_rain}")
shoot(dry "${_low}" "${_across}" "${_dry}")
judge(rain rain "${WORK}/weather-dry-${DRIVER}.bmp")
