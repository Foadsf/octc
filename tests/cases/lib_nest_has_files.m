function ok = lib_nest_has_files(dirname, minimum)
  listing = {'a', 'b', 'c'};
  function ok = enough()
    ok = numel(listing) >= minimum;
  end
  if enough()
    ok = true;
  else
    ok = false;
  end
end

