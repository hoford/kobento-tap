\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: main vol .n vol-muted .n 140 vol-set .n vol .n -5 vol-set .n vol .n
  -1 vol-mute .n vol-muted .n 0 vol-mute .n vol-muted .n ;
