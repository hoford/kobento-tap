\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: go ( -- ) s" text" arg-s .n .s  s" a&b" arg-s .n .s  s" pct" arg-s .n .s  s" bad" arg-s .n .s  s" plain" arg-s .n .s ;
: main ['] go act:go on-action ;
