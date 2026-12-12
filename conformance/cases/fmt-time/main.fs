\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: t ( epoch -- ) dup t:hm fmt-time .s dup t:hms fmt-time .s dup t:date fmt-time .s
  dup t:dow fmt-time .s dup t:rel fmt-time .s 9 fmt-time .s ;
: main
  epoch t   epoch 3725 + t   epoch 90000 - t   0 t   951782400 t   -86400 t
  59 fmt-dur .s  3600 fmt-dur .s  90061 fmt-dur .s  -1 fmt-dur .s  tz .n ;
