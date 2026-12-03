"""The --suggest option of tools/gen_tuner8s.py reports a missing or unknown id instead of raising, and the generators
reject an unknown option instead of ignoring it."""

import pytest

import gen_fncopy
import gen_tuner8s


@pytest.mark.parametrize("main", [gen_tuner8s.main, gen_fncopy.main])
def test_unknown_option_is_an_error(main, capsys):
    with pytest.raises(SystemExit) as e:
        main(["--no-such-option"])
    assert e.value.code == 2
    assert "--no-such-option" in capsys.readouterr().err


def test_suggest_without_id_prints_usage(capsys):
    assert gen_tuner8s.main(["--suggest"]) == 2
    assert "usage" in capsys.readouterr().err


def test_suggest_with_unknown_id_names_the_known_ids(capsys):
    assert gen_tuner8s.main(["--suggest", "NOSUCH"]) == 2
    err = capsys.readouterr().err
    assert "NOSUCH" in err
    assert gen_tuner8s.FNS[0].id in err
