\ open-meteo: implements weather.current@1.   caps: web.http (api.open-meteo.com) web.json
\ No API key. Numbers are emitted in canonical units; *_text follows the user's units.

: url ( -- s )
  s" https://api.open-meteo.com/v1/forecast?latitude="  cfg:lat 4 f>str s+
  s" &longitude=" s+  cfg:lon 4 f>str s+
  s" &current=temperature_2m,weather_code,wind_speed_10m" s+
  s" &daily=temperature_2m_max,temperature_2m_min&forecast_days=1&timezone=auto" s+ ;

\ WMO weather interpretation codes → the Shape's condition enum
: wmo>cond ( code -- enum )
  dup 0 = if drop 0 exit then            \ clear
  dup 3 <= if drop 1 exit then           \ cloudy
  dup 48 <= if drop 2 exit then          \ fog
  dup 57 <= if drop 3 exit then          \ drizzle
  dup 67 <= if drop 4 exit then          \ rain
  dup 77 <= if drop 5 exit then          \ snow
  dup 82 <= if drop 4 exit then          \ rain showers
  dup 86 <= if drop 5 exit then          \ snow showers
  drop 6 ;                               \ thunderstorm

: cond>text ( enum -- s )
  dup 0 = if drop s" Clear" exit then
  dup 1 = if drop s" Cloudy" exit then
  dup 2 = if drop s" Fog" exit then
  dup 3 = if drop s" Drizzle" exit then
  dup 4 = if drop s" Rain" exit then
  5 = if s" Snow" else s" Storm" then ;

: temp-text ( j path -- s )               \ "18°" from a JSON number
  j@ throw  j>f throw  u:degC st:short fmt-unit ;

: got ( resp status -- )
  200 <> if drop s" http" err! commit exit then
  resp-json throw >r
  r@ jp" current.temperature_2m" j@ throw j>f throw
     fdup #temp f>field  u:degC st:short fmt-unit #temp_text s>field
  r@ jp" current.weather_code" j@ throw j>n throw
     wmo>cond dup #condition n>field  cond>text #condition_text s>field
  r@ jp" current.wind_speed_10m" j@ throw j>f throw
     u:kmh st:short fmt-unit #wind_text s>field
  r@ jp" daily.temperature_2m_max[0]" temp-text s" H " swap s+ #hi_text s>field
  r> jp" daily.temperature_2m_min[0]" temp-text s" L " swap s+ #lo_text s>field
  epoch t:hm fmt-time s" Updated " swap s+ #updated_text s>field
  commit ;

: safe-got ( resp status -- )             \ a malformed reply is a stale frame, not a fault
  ['] got catch ?dup if
    s" parse " swap n>str s+ l:warn log  2drop
    s" parse" err! commit
  then ;

: poll ( -- )
  GET url http throw
  ['] safe-got swap send drop ;

: main ( -- )
  cfg:place #place s>field
  poll
  ['] poll cfg:interval every drop
  ['] poll act:refresh on-action ;
