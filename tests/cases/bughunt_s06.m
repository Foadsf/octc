1;
% bughunt_s06 - ~ in a multi-assignment output list (S6). Note: ~
% in a function *definition* output list is a syntax error in Octave.
function [a, b] = two()
  a = 1;
  b = 2;
end
function [a, y] = wrapper()
  [~, y] = two();
  a = 0;
end
[~, v] = wrapper();
disp(v)
[w, ~] = two();
disp(w)
