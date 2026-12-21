function legend(varargin)
  // legend([handles,] "a", "b" ... or ["a" "b"] [, position [, box]]); position is a name or its number
  names = ["out_upper_right" "out_upper_left" "out_lower_right" "out_lower_left" "in_upper_right" "in_upper_left" "in_lower_right" "in_lower_left"];
  places = ["northeastoutside" "northwestoutside" "southeastoutside" "southwestoutside" "northeast" "northwest" "southeast" "southwest"];
  l = list();
  place = "";
  for k = 1:size(varargin)
    v = varargin(k);
    if type(v) == 10 then
      for i = 1:size(v, "*")
        j = find(names == v(i));
        if j <> [] then place = places(j); else l($ + 1) = v(i); end
      end
    elseif type(v) == 1 & size(v, "*") == 1 then
      if v < 0 & v >= -4 then place = places(-v); end
      if v >= 1 & v <= 4 then place = places(4 + v); end
    end
  end
  if place <> "" then l($ + 1) = "location"; l($ + 1) = place; end
  %gui_legend(l(:));
endfunction
