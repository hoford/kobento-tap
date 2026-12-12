\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: go ( -- ) s" go" .s  s" by" arg-n .n .n  s" name" arg-s .n .s  s" none" arg-n .n .n ;
: stop ( -- ) s" stop" .s ;
: main ['] go act:go on-action  ['] stop act:stop on-action ;
