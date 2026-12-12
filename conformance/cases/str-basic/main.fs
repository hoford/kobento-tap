\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: main
  s" foo" s" bar" s+ .s   s" héllo" s-len .n   s" a" s" a" s= .n   s" a" s" b" s= .n
  s" héllo wörld" 4 s-trunc .s   s" abc" 5 s-trunc .s   s" abc" 0 s-trunc .s   s" abc" 3 s-trunc .s
  -42 n>str .s   0 n>str .s   -2147483648 n>str .s
  0.125e 2 f>str .s   2.675e 2 f>str .s   2.5e 0 f>str .s   3.5e 0 f>str .s   -0.3e 0 f>str .s
  1e 9 f>str .s   1e 20 f>str .s   123456.789e 3 f>str .s   -1e-9 3 f>str .s
  s"   -42abc" str>n .n .n   s" abc" str>n .n .n   s" 99999999999" str>n .n .n   s" -99999999999" str>n .n .n
  s" +7" str>n .n .n   s" - 7" str>n .n .n
  s"  2.5e3x" str>f .n .f   s" .5" str>f .n .f   s" e5" str>f .n .f   s" 1e" str>f .n .f   s" -1.5e-2" str>f .n .f
  s" 1e999" str>f .n .f   s" 3." str>f .n .f ;
