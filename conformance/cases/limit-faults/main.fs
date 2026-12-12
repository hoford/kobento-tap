\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: bad 1 0 / ;
: main ['] bad act:go on-action ;
