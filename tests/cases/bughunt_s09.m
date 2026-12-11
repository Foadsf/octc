function bughunt_s09()
% bughunt_s09 - anonymous function calling a nested function keeps
% its captures (S9). A function file: Octave does not implement
% nested functions inside script-local functions.
  disp(outer())
  function r = outer()
    shared = 10;
    function y = nested(a)
      y = a + shared;
    end
    f = @(a) nested(a);
    r = f(5);
  end
end
