import sys
p = sys.argv[1]; s = open(p).read()
old = """	mutex_unlock(&tp_mutex);

	if (tp->op->init_cache)"""
new = """	mutex_unlock(&tp_mutex);

	if (!tp->op) {
		/* OPD2407: topology module (mtk-mml-<soc>) not loaded -> fail instead of oopsing */
		mml_err("no topology registered for %s", ip);
		return ERR_PTR(-ENODEV);
	}
	if (tp->op->init_cache)"""
assert s.count(old) == 1; open(p, 'w').write(s.replace(old, new))
