1;
% bughunt_s06 - ~ in a function output list (S6)
[~, v] = wrapper();
disp(v)
[w, ~] = two();
disp(w)

function [a, b] = two()
  a = 1;
  b = 2;
end
function [~, y] = wrapper()
  [~, y] = two();
end
