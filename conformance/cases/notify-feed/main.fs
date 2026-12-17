\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: row ( i -- ) dup notif-app .s dup notif-title .s dup notif-text .s notif-time .n ;
: main notif-count dup .n 0 do i row loop
  1 notif-dismiss .n 0 notif-open .n 5 notif-title s-len .n ;
