function [M, txt] = fscanfMat(file)
  // numeric table of a text file; leading lines that are not numbers are returned as text
  t = mgetl(file); M = []; txt = [];
  for i = 1:size(t, "*")
    w = tokens(t(i), [" ", ascii(9), ","]);
    if w == [] then continue; end
    v = strtod(w);
    if M == [] & or(isnan(v) & convstr(w) <> "nan") then txt = [txt; t(i)]; else M = [M; v']; end
  end
endfunction
