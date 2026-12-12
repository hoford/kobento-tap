\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: spaces ( j ior -- ) .n dup j-len .n  dup 0 j-at throw s" name" j@ throw j>s throw .s  1 j-at throw s" unread" j@ throw j>n throw .n ;
: msgs ( j ior -- ) .n 0 j-at throw s" text" j@ throw j>s throw .s ;
: sent ( j ior -- ) .n dup s" id" j@ throw j>s throw .s s" echo" j@ throw j>s throw .s ;
: events ( j ior -- ) .n 0 j-at throw s" title" j@ throw j>s throw .s ;
: main
  g-account .n .s
  ['] spaces gchat-spaces .n
  s" spaces/A" 10 ['] msgs gchat-messages .n
  s" On my way" s" spaces/A" ['] sent gchat-send .n
  epoch dup 86400 + ['] events gcal-events .n ;
