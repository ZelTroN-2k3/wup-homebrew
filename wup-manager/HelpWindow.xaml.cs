using System.Windows;
using WupManager.Services;

namespace WupManager;

public partial class HelpWindow : Window
{
    public HelpWindow(Window owner)
    {
        InitializeComponent();
        Owner = owner;
        Title = Loc.T("help_win_title");
        H1Txt.Text = Loc.T("help_h1"); P1Txt.Text = Loc.T("help_p1");
        H2Txt.Text = Loc.T("help_h2"); P2Txt.Text = Loc.T("help_p2");
        H3Txt.Text = Loc.T("help_h3"); P3Txt.Text = Loc.T("help_p3");
        H4Txt.Text = Loc.T("help_h4"); P4Txt.Text = Loc.T("help_p4");
        CloseBtn.Content = Loc.T("btn_close");
    }

    private void CloseBtn_Click(object sender, RoutedEventArgs e) => Close();
}
