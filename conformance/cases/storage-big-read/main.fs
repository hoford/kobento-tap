\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: main s" 0123456789" s" f" file! .n  s" 0123456789" s" f" file+ .n  s" f" file@ .n .s ;
