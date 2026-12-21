function v = optimget(opts, key, default)
  v = [];
  if isfield(opts, key) then v = opts(key); end
  if v == [] & argn(2) > 2 then v = default; end
endfunction
