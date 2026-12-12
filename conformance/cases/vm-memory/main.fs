\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
variable x  fvariable fx  42 constant k  2.5e fconstant fk
create tbl 10 , 20 , 30 ,
create buf 8 allot
create ftbl 1.5e f, 2.5e f,
: main
  7 x !  x @ .n   5 x +!  x @ .n   k .n   fk .f
  tbl 2 cells + @ .n   tbl @ .n
  65 buf c!  66 buf 1+ c!  buf c@ .n  buf 1+ c@ .n  300 buf c!  buf c@ .n
  3.25e fx f!  fx f@ .f   ftbl 4 + f@ .f
  here .n ;
