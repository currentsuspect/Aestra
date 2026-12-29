# Decoding for .ogg and .opus files; see VERSION.md. Plain C, no per-CPU code: an hour of music decodes in seconds.
enable_language(C)
add_library(AestraOggDecoder STATIC
    ../stb/stb_vorbis.c
    ogg/src/framing.c
    opus/celt/bands.c
    opus/celt/celt.c
    opus/celt/celt_decoder.c
    opus/celt/celt_lpc.c
    opus/celt/cwrs.c
    opus/celt/entcode.c
    opus/celt/entdec.c
    opus/celt/entenc.c
    opus/celt/kiss_fft.c
    opus/celt/laplace.c
    opus/celt/mathops.c
    opus/celt/mdct.c
    opus/celt/modes.c
    opus/celt/pitch.c
    opus/celt/quant_bands.c
    opus/celt/rate.c
    opus/celt/vq.c
    opus/silk/CNG.c
    opus/silk/LPC_analysis_filter.c
    opus/silk/LPC_fit.c
    opus/silk/LPC_inv_pred_gain.c
    opus/silk/NLSF2A.c
    opus/silk/NLSF_decode.c
    opus/silk/NLSF_stabilize.c
    opus/silk/NLSF_unpack.c
    opus/silk/PLC.c
    opus/silk/bwexpander.c
    opus/silk/bwexpander_32.c
    opus/silk/code_signs.c
    opus/silk/dec_API.c
    opus/silk/decode_core.c
    opus/silk/decode_frame.c
    opus/silk/decode_indices.c
    opus/silk/decode_parameters.c
    opus/silk/decode_pitch.c
    opus/silk/decode_pulses.c
    opus/silk/decoder_set_fs.c
    opus/silk/gain_quant.c
    opus/silk/init_decoder.c
    opus/silk/lin2log.c
    opus/silk/log2lin.c
    opus/silk/pitch_est_tables.c
    opus/silk/resampler.c
    opus/silk/resampler_private_AR2.c
    opus/silk/resampler_private_IIR_FIR.c
    opus/silk/resampler_private_down_FIR.c
    opus/silk/resampler_private_up2_HQ.c
    opus/silk/resampler_rom.c
    opus/silk/shell_coder.c
    opus/silk/sort.c
    opus/silk/stereo_MS_to_LR.c
    opus/silk/stereo_decode_pred.c
    opus/silk/sum_sqr_shift.c
    opus/silk/table_LSF_cos.c
    opus/silk/tables_LTP.c
    opus/silk/tables_NLSF_CB_NB_MB.c
    opus/silk/tables_NLSF_CB_WB.c
    opus/silk/tables_gain.c
    opus/silk/tables_other.c
    opus/silk/tables_pitch_lag.c
    opus/silk/tables_pulses_per_block.c
    opus/src/opus.c
    opus/src/opus_decoder.c
    opus/src/opus_multistream.c
    opus/src/opus_multistream_decoder.c
    opusfile/src/info.c
    opusfile/src/internal.c
    opusfile/src/opusfile.c
    opusfile/src/stream.c
)
target_compile_definitions(AestraOggDecoder PRIVATE OPUS_BUILD USE_ALLOCA HAVE_LRINT HAVE_LRINTF OP_DISABLE_HTTP _CRT_SECURE_NO_WARNINGS)
target_compile_options(AestraOggDecoder PRIVATE $<IF:$<C_COMPILER_ID:MSVC>,/w,-w>)
target_include_directories(AestraOggDecoder
    PUBLIC ../stb opusfile/include opus/include ogg/include
    PRIVATE opus opus/celt opus/silk opus/silk/float
)
set_target_properties(AestraOggDecoder PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(UNIX)
    target_link_libraries(AestraOggDecoder PUBLIC m)
endif()
