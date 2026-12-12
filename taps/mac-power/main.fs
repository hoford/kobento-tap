\ mac-power: implements power.battery@1.   caps: system.power

: source ( -- s )
  batt-pct 0< if s" No battery" exit then
  batt-charging if s" Charging" exit then
  on-ac if s" Power adapter" else s" On battery" then ;

: remaining ( -- s )
  batt-mins dup 0< if drop s" " exit then
  s>f u:mins st:short fmt-unit s"  left" s+ ;

: poll ( -- )
  batt-pct dup #pct n>field
  dup 0< if drop s" --" else s>f u:pct st:short fmt-unit then #pct_text s>field
  batt-charging negate #charging n>field     \ Forth true is -1; the Shape says 0/1
  on-ac negate #on_ac n>field
  source #source_text s>field
  remaining #remain_text s>field
  commit ;

: main ( -- )  poll  ['] poll cfg:interval every drop ;
