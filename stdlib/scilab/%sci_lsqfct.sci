function v = %sci_lsqfct(x, fct, m)
  if type(fct) == 15 then
    g = fct(1); fct(1) = null();
    v = g(x, m, fct(:));
  else
    v = fct(x, m);
  end
endfunction
