\ Pure words the dashboard document runs in the player, not in a Tap.
\ make_dashboard.py lowers each one with `tapc lower` into a json2rc expression, so the
\ player recomputes it whenever an input variable changes. The Taps send raw values only.

rc: pct-of ( F: part whole -- pct )        \ memory: the Tap sends bytes, the doc shows %
  f/ 100e f* ;

rc: unit ( F: pct -- u )                   \ 0..100 → 0..1, clamped
  0e 100e fclamp 100e f/ ;

rc: gauge-sweep ( F: pct -- deg )          \ a 270° gauge
  unit 270e f* ;

rc: bar ( F: pct width -- px )             \ a horizontal bar's filled length
  fswap unit f* ;

rc: spark ( F: pct height -- px )          \ a sparkline column's height
  fswap unit f* 2e fmax ;
