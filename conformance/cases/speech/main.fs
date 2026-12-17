\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: main s" Hello there" say .n hush .n heard-state .n listen .n heard .s heard-state .n ;
