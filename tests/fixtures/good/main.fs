\ Emits every kind of field, handles two actions.
variable val
: show ( -- )
  val @ s>f #value f>field
  s" hi" #label s>field
  2.5e 1 #items.v f>item  2 #items list-n!
  commit ;
: bump ( -- )  s" by" arg-n drop val +! show ;
: same ( -- )  show ;
: main ( -- )
  42 val !  show
  ['] bump act:bump on-action
  ['] same act:same on-action ;
