function %sci_label(which, args)
  // title, xlabel, ylabel, zlabel ([axes,] text [, property, value ...])
  if typeof(args(1)) == "handle" then a = args(1); args(1) = null(); else a = gca(); end
  l = get(a, which); l.text = args(1);
  for k = 2:2:size(args) - 1
    select convstr(args(k))
    case "fontsize" then l.font_size = args(k + 1);
    case "color" then
      if type(args(k + 1)) == 1 & size(args(k + 1), "*") == 3 then v = args(k + 1) * 255; l.font_foreground = color(v(1), v(2), v(3));
      elseif type(args(k + 1)) == 10 then
        i = find(["r" "g" "b" "k" "w" "c" "m" "y"] == args(k + 1)); nm = ["red" "green" "blue" "black" "white" "cyan" "magenta" "yellow"];
        if i <> [] then l.font_foreground = color(nm(i)); else l.font_foreground = color(args(k + 1)); end
      else l.font_foreground = args(k + 1); end
    case "edgecolor" then l.foreground = args(k + 1);
    case "backgroundcolor" then l.background = args(k + 1);
    case "rotation" then l.font_angle = args(k + 1);
    case "visible" then l.visible = args(k + 1);
    case "position" then l.position = args(k + 1);
    end
  end
endfunction
