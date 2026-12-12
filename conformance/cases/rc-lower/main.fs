\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
rc: pct-of ( F: used total -- pct ) f/ 100e f* ;
rc: sweep ( F: pct -- deg ) 0e 100e fclamp 2.7e f* ;
rc: both ( F: u t -- deg ) pct-of sweep ;
rc: shape ( F: a b -- c ) fover fover f* frot frot fswap f- fabs fsqrt fmax fnegate ;
rc: trig ( F: x -- y ) fdup fsin fswap fcos fatan2 0.5 f** ffloor fround fmin ;
2.5e fconstant two5
rc: uses-const ( F: x -- y ) two5 f* ;
: main 3e 4e pct-of .f  80e sweep .f  1e 4e both .f  2e 3e shape .f  0.7e uses-const .f ;
