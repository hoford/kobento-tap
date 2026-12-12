\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: main cfg:place .s cfg:zone .s cfg:lat .f cfg:n .n u:pct .n st:long .n t:dow .n GET .n POST .n l:warn .n sort:mem .n
  act:b .n #items .n #items.cap .n #items.t .n #out .n ;
