\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: main s" note" doc@ .n .s  s" note" kv@ .n .s  doc-count .n ;
