function xnumb(x, y, nums, bx, ang)
  for k = 1:size(nums, "*"), xstring(x(k), y(k), string(nums(k))); end
endfunction
