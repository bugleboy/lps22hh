# Coding standard deviations

### QL section 7 Design by Contract - src/lps22hh.c
- Deviation: argument and state checks return `LPS22HH_E_ARG` or
  `LPS22HH_E_STATE` instead of asserting.
- Justification: a portable library cannot choose the application's assertion
  handler, and the state can change at run time after a bus fault.
- Scope: the public functions
- Approved: Ron Chase 2026-12-24
