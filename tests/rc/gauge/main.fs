\ rc-gauge: implements rc.gauge@1. Sets f and g from the action's arguments, and sends what the
\ VM computes from them, so the test can compare it with what the document computes.
rc: sweep ( F: pct -- deg ) 0e 100e fclamp 2.7e f* ;
rc: shape ( F: a b -- c ) fover fover f* frot frot fswap f- fabs fsqrt fmax fnegate 0.25e f* ;
rc: trig ( F: x y -- z ) fatan2 fsin 3e f** ;

fvariable f  fvariable g
: arg ( key -- ) ( F: -- r ) arg-s drop str>f drop ;
: set ( -- )
  s" f" arg f f!  s" g" arg g f!
  f f@ #f f>field  g f@ #g f>field
  f f@ sweep #vm_sweep f>field
  f f@ g f@ shape #vm_shape f>field
  f f@ g f@ trig #vm_trig f>field
  s" f=" f f@ 3 f>str s+ #s s>field
  commit ;
: main ( -- ) ['] set act:set on-action ;
