\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: show ( -- )
  2.5e #f f>field  7 #n n>field  s" hi" #s s>field
  1.5e 0 #items.v f>item  s" a" 0 #items.t s>item  2 #items list-n!
  \ numbers into string fields convert at run time (a literal field id is checked when compiling)
  3.75e #out 0 + f>field  42 1 #items.t 0 + n>item  9 #f 0 + n>field
  commit ;
: again ( -- ) show ;
: broken ( -- ) s" stale-data" err! commit ;
: main show ['] again act:go on-action ['] broken act:stop on-action ;
