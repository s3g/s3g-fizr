# clap-wrapper 0.18 advertises every output as main and suppresses processing
# if even one output is absent. FIZR needs optional mono auxes. Adapt just
# this target's build copies, never the SDK checkout or another plugin.
set(adapter fizr_vst3-clap-wrapper-vst3-lib)
get_target_property(wrapper_sources ${adapter} SOURCES)
function(fizr_replace original replacement)
  string(FIND "${code}" "${original}" pos)
  if(pos EQUAL -1)
    message(FATAL_ERROR "Review FIZR's VST3 bus adapter for ${source}")
  endif()
  string(REPLACE "${original}" "${replacement}" updated "${code}")
  set(code "${updated}" PARENT_SCOPE)
endfunction()

set(adapted 0)
set(output_sources "")
foreach(source IN LISTS wrapper_sources)
  if(source MATCHES "/(wrapasvst3|detail/vst3/process)\\.cpp$")
    get_filename_component(parent "${source}" DIRECTORY)
    get_filename_component(name "${source}" NAME)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
    file(READ "${source}" code)
    if(name STREQUAL "wrapasvst3.cpp")
      target_include_directories(${adapter} PRIVATE "${parent}")
      # Hosts restoring a stereo project can request just Main or a prefix of the mono buses.
      # Keep the wrapper's channel-count validation for every requested bus.
      fizr_replace("if (inc != numIns || ouc != numOuts) return kResultFalse;"
                   "if (inc != numIns || numOuts < 1 || numOuts > ouc || !outputs) return kResultFalse;")
      fizr_replace("if (is_input && !(info->flags & CLAP_AUDIO_PORT_IS_MAIN))"
                   "if (!(info->flags & CLAP_AUDIO_PORT_IS_MAIN))")
      fizr_replace("addAudioOutput(name16, spk, bustype, Vst::BusInfo::kDefaultActive);"
                   "addAudioOutput(name16, spk, bustype, index ? 0 : Vst::BusInfo::kDefaultActive);")
      fizr_replace("bus.busType = Vst::kMain;  // outputs are always main"
                   "bus.busType = index ? Vst::kAux : Vst::kMain;
          if (index) bus.flags = 0;")
    else()
      # Only expose the wrapper's src directory to the target. Its detail/vst3
      # directory contains process.h, which shadows the Windows CRT header
      # and pulls in VST interfaces before the SDK renames its state methods.
      fizr_replace([[#include "process.h"]] [[#include "detail/vst3/process.h"]])
      fizr_replace([[#include "parameter.h"]] [[#include "detail/vst3/parameter.h"]])
      fizr_replace([[#include "../clap/automation.h"]] [[#include "detail/clap/automation.h"]])
      # Keep the offsets of every scene recall, even inside one offline block.
      fizr_replace("if (k->getPoint(nums - 1, offset, value) == kResultOk)
          {
            // create MIDI event"
          "for (int point = param->controller == Vst::ControllerNumbers::kCtrlProgramChange ? 0 : nums - 1;
               point >= 0 && point < nums; ++point)
          if (k->getPoint(point, offset, value) == kResultOk)
          {
            // create MIDI event")
      fizr_replace("if (_vstdata->outputs && i < (uint32_t)_vstdata->numOutputs &&"
                   "_output_ports[i].data32 = nullptr;
      if (i && !_audiooutputs->at(i)->isActive()) continue;
      if (_vstdata->outputs && i < (uint32_t)_vstdata->numOutputs &&")
      fizr_replace("_output_ports[i].data32 = _vstdata->outputs[i].channelBuffers32;
      }
      else"
                   "_output_ports[i].data32 = _vstdata->outputs[i].channelBuffers32;
        _vstdata->outputs[i].silenceFlags = 0;
      }
      else if (!i)")
    endif()
    set(source "${CMAKE_CURRENT_BINARY_DIR}/fizr-${name}")
    file(CONFIGURE OUTPUT "${source}" CONTENT "@code@" @ONLY)
    math(EXPR adapted "${adapted} + 1")
  endif()
  list(APPEND output_sources "${source}")
endforeach()
if(NOT adapted EQUAL 2)
  message(FATAL_ERROR "Could not identify both FIZR VST3 bus adapter sources")
endif()
set_property(TARGET ${adapter} PROPERTY SOURCES "${output_sources}")
