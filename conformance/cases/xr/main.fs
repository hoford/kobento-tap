\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: main head-yaw .f head-pitch .f head-roll .f
  0 hand-seen .n 1 hand-seen .n 1 hand-pinch .f 1 hand-pos .f .f .f 0 hand-pinch .f
  room-floor .f room-planes .n ;
