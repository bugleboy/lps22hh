# Static analysis deviations

Driver (`src/`, `include/`): none.

### Cppcheck constParameterCallback - examples/stm32u5_hal/lps_port.c portRead, portWrite
- Justification: `void *ctx` is fixed by the `LPS22HH_ReadFn` and
  `LPS22HH_WriteFn` callback types.
- Scope: these two functions, suppressed inline
- Approved: Ron Chase 2026-12-24
