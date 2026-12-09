function r = lib_nest_counter_demo(start)
  count = start;
  total = 0;
  function bump(by)
    count = count + by;
    total = total + count;
    loc = by * 2;          % local to bump (not used in the parent)
    tmp = loc;             % tmp is also used by the parent: shared
  end
  bump(1);
  bump(2);
  tmp = 'parent tmp';
  bump(3);
  r = [count total];
  disp(tmp);
end

