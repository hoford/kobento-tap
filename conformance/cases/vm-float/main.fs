\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: main
  1.5e 2e f* .f   10 s>f 4e f/ .f   1e 3e f/ .f   0.1e 0.2e f+ .f
  2e 3e f< .n   2e 2e f= .n   2e 3e f<> .n   3e 2e f> .n   2e 2e f<= .n   2e 2e f>= .n   0e f0= .n
  5e 0e 1e fclamp .f   -1 1e 2e fifelse .f   0 1e 2e fifelse .f
  2.5e fround .f   -2.5e fround .f   0.5e fround .f   1.49999e fround .f   -0.4e fround .f
  2.7e ffloor .f   -2.2e ffloor .f   7.5e 2e fmod .f   -7.5e 2e fmod .f
  2e 10e f** .f   2e 0.5e f** .f   1e 1e fatan2 .f   -1e -1e fatan2 .f
  2e fsqrt .f   1e fsin .f   1e fcos .f   1e ftan .f   100e fsin .f   0.5e fcos .f
  3e fnegate .f   -3e fabs .f   1e 2e fmin .f   1e 2e fmax .f
  0e 0e f/ fdup .f   1e fmin .f   0e 0e f/ 1e fmax .f
  1e 0e f/ .f   -1e 0e f/ .f   -1e fsqrt .f
  1e10 f>s .n   -1e10 f>s .n   0e 0e f/ f>s .n   2.9e f>s .n   -2.9e f>s .n
  1e 2e 3e frot .f .f .f   1e 2e fover .f .f .f   1e 2e fnip .f   fdepth .n
  16777217 s>f f>s .n   123456789 s>f .f ;
