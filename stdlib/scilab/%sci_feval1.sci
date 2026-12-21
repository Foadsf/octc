function y = %sci_feval1(f, x)
  // f(x), where f may be list(function, extra arguments...)
  if type(f) == 15 then
    g = f(1); f(1) = null();
    y = g(x, f(:));
  else
    y = f(x);
  end
endfunction
