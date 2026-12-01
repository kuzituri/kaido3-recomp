include(CheckIPOSupported)

check_ipo_supported(RESULT IPO_SUPPORTED OUTPUT IPO_ERROR)

function(EnableFastReleaseMode TargetName)
    message("> Enabling optimization for: ${TargetName}")
    if(MSVC)
        set(_use_ltcg TRUE)
        if(DEFINED PS2X_DISABLE_LTCG AND PS2X_DISABLE_LTCG)
            set(_use_ltcg FALSE)
        endif()
        target_compile_options(${TargetName} PRIVATE
            $<$<CONFIG:Release>:
                /O2 # speed
                /Ob2 # inline aggressively
                /Oi # intrinsics
                $<$<BOOL:${_use_ltcg}>:/GL> # whole program opt
                /Gy # function-level linking
                /Gw # global data in COMDAT
                /GF # string pooling
                /Zc:inline # remove unreferenced inline
                # No /fp:fast: it can change float results of the recompiled PS2 FPU/VU code
                # and of GS math. /fp:precise (the default) does not contract a*b+c into FMA
                # under /arch:AVX2; /fp:contract is not passed (verified with cl 19.52).
                /fp:precise
                /DNDEBUG
                /arch:AVX2 # Advanced Vector Extensions 2
                /GS- # Disable Buffer Security Check (faster)
                /Qspectre- # Disable Spectre mitigations (faster)
            >
        )

        if(TARGET ${TargetName})
            target_link_options(${TargetName} PRIVATE
                $<$<CONFIG:Release>:
                    $<$<BOOL:${_use_ltcg}>:/LTCG> # link-time code generation
                    /OPT:REF # remove unreferenced
                    /OPT:ICF # fold identical COMDATs
                >
            )
        endif()
    endif()

    # IPO makes CMake add /GL and /LTCG itself, so it must follow the same switch as the flags above.
    if(MSVC AND NOT _use_ltcg)
        # PS2X_DISABLE_LTCG=ON: no IPO, no /GL, no /LTCG.
    elseif(IPO_SUPPORTED)
        set_property(TARGET ${TargetName} PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
    else()
        message(WARNING "Interprocedural optimization not supported: ${ipo_error}")
    endif()
endfunction()