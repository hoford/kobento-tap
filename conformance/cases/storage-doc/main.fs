\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: main s" shared value" s" note" doc! .n  s" mine" s" note" kv! .n ;
