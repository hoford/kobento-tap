\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: u ( unit -- ) ( F: r -- ) fdup fdup dup st:short fmt-unit .s  dup st:long fmt-unit .s  st:value fmt-unit .s ;
: each ( F: r -- ) 10 0 do fdup i u loop fdrop ;
: main  42.5e each  0e each  -3.7e each  1234567e each  9.99e each  0.004e each
  95e u:mins st:short fmt-unit .s  -1e u:mins st:short fmt-unit .s
  100000e u:s st:short fmt-unit .s  -0.4e u:degC st:short fmt-unit .s ;
